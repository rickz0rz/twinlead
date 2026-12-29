#!/bin/bash
# Builds the app for macOS and makes twinlead.app.
#
# Run it on a Mac, after scripts/build-desktop-deps.sh:
#   packaging/macos/make-app.sh
#
# Output: build_macos/twinlead.app and build_macos/twinlead-macos-<arch>.dmg
#
# The app contains the libraries of build-deps/macos-<arch> (FFmpeg with the patches of the app,
# libplacebo and libmpv) and the Homebrew libraries that they need. It does not contain the fonts
# of the Switch.
#
# Signing:
#   TWINLEAD_SIGN_IDENTITY  The "Developer ID Application" identity in the keychain. Without it,
#                           the script signs the app ad hoc. macOS then blocks the app on other
#                           computers until the user allows it.
#   TWINLEAD_NOTARY_KEY, TWINLEAD_NOTARY_KEY_ID, TWINLEAD_NOTARY_ISSUER
#                           An App Store Connect API key (the .p8 file, its key ID and the issuer
#                           ID). With these, the script sends the app and the disk image to Apple
#                           for notarization, and staples a ticket to each.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
ARCH=$(uname -m)
DEPS="$ROOT/build-deps/macos-$ARCH"
BUILD="$ROOT/build_macos"
APP="$BUILD/twinlead.app"
DMG="$BUILD/twinlead-macos-$ARCH.dmg"

if [ ! -f "$DEPS/lib/libmpv.dylib" ]; then
    echo "There is no libmpv in $DEPS. Run scripts/build-desktop-deps.sh first." >&2
    exit 1
fi

GENERATOR=()
if command -v ninja >/dev/null; then
    GENERATOR=(-G Ninja)
fi
# CMake cannot change the generator of a build folder. When ninja is new or gone, start again.
WANTED=$([ ${#GENERATOR[@]} -gt 0 ] && echo Ninja || echo "Unix Makefiles")
if [ -f "$BUILD/CMakeCache.txt" ] && ! grep -q "^CMAKE_GENERATOR:INTERNAL=$WANTED\$" "$BUILD/CMakeCache.txt"; then
    rm -rf "$BUILD/CMakeCache.txt" "$BUILD/CMakeFiles"
fi
# The oldest macOS that the app supports. scripts/build-desktop-deps.sh uses the same value.
TARGET=26.0
export MACOSX_DEPLOYMENT_TARGET=$TARGET
cmake -S "$ROOT" -B "$BUILD" ${GENERATOR[@]+"${GENERATOR[@]}"} -DPLATFORM_DESKTOP=ON -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$TARGET" \
    -DCMAKE_PREFIX_PATH="$DEPS" -DTWINLEAD_MAC_APP=ON
cmake --build "$BUILD" --parallel

VERSION=$(grep -E '^set\(VERSION_(MAJOR|MINOR|ALTER) ' "$ROOT/CMakeLists.txt" | sed -E 's/.*"([0-9]+)".*/\1/' | paste -sd. -)

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$APP/Contents/Frameworks"
cp "$BUILD/twinlead" "$APP/Contents/MacOS/"
cp -R "$BUILD/resources" "$APP/Contents/Resources/"
if [ -d "$APP/Contents/Resources/resources/font" ] &&
    ls "$APP/Contents/Resources/resources/font" | grep -q '^switch_'; then
    echo "The app contains the fonts of the Switch." >&2
    exit 1
fi

# Copy the libraries that are not part of macOS into Contents/Frameworks, and make the program
# and the libraries find them there.
python3 -I "$ROOT/packaging/macos/bundle-libs.py" "$APP/Contents/MacOS/twinlead" "$APP/Contents/Frameworks"

# The icon.
ICONSET="$BUILD/twinlead.iconset"
rm -rf "$ICONSET"
mkdir -p "$ICONSET"
for size in 16 32 128 256 512; do
    sips -z $size $size "$ROOT/branding/twinlead-icon-1024.png" --out "$ICONSET/icon_${size}x${size}.png" >/dev/null
    double=$((size * 2))
    sips -z $double $double "$ROOT/branding/twinlead-icon-1024.png" --out "$ICONSET/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/twinlead.icns"

# The oldest macOS that the app runs on is the newest minimum of the program and its libraries.
MINIMUM=$(for file in "$APP/Contents/MacOS/twinlead" "$APP"/Contents/Frameworks/*.dylib; do
    otool -l "$file" | awk '/LC_BUILD_VERSION/ {found = 1} found && $1 == "minos" {print $2; exit}'
done | sort -t. -k1,1n -k2,2n | tail -1)

# A library from Homebrew can need a newer macOS than the target, when Homebrew built it for the
# macOS of this computer. With TWINLEAD_CHECK_MINIMUM=1 (in CI), that stops the script.
if [ "$(printf '%s\n%s\n' "$TARGET" "$MINIMUM" | sort -t. -k1,1n -k2,2n | tail -1)" != "$TARGET" ]; then
    echo "The app needs macOS $MINIMUM, but the target is macOS $TARGET." >&2
    for file in "$APP/Contents/MacOS/twinlead" "$APP"/Contents/Frameworks/*.dylib; do
        minos=$(otool -l "$file" | awk '/LC_BUILD_VERSION/ {found = 1} found && $1 == "minos" {print $2; exit}')
        [ "$minos" = "$MINIMUM" ] && echo "  $(basename "$file"): macOS $minos" >&2
    done
    if [ "${TWINLEAD_CHECK_MINIMUM:-}" = 1 ]; then
        exit 1
    fi
fi

sed -e "s/@VERSION@/$VERSION/g" -e "s/@MINIMUM@/$MINIMUM/g" "$ROOT/packaging/macos/Info.plist" \
    >"$APP/Contents/Info.plist"

# Sign the libraries first, then the app.
IDENTITY="${TWINLEAD_SIGN_IDENTITY:--}"
SIGN_OPTIONS=(--force --timestamp --options runtime)
if [ "$IDENTITY" = "-" ]; then
    SIGN_OPTIONS=(--force)
    echo "No TWINLEAD_SIGN_IDENTITY: the app is signed ad hoc."
fi
for library in "$APP"/Contents/Frameworks/*.dylib; do
    codesign "${SIGN_OPTIONS[@]}" --sign "$IDENTITY" "$library"
done
codesign "${SIGN_OPTIONS[@]}" --sign "$IDENTITY" "$APP"
codesign --verify --deep --strict "$APP"

NOTARIZE=0
if [ "$IDENTITY" != "-" ] && [ -n "${TWINLEAD_NOTARY_KEY:-}" ]; then
    NOTARIZE=1
fi

# Sends a file to Apple and waits for the result. The connection to Apple can stop without an
# error, and the --timeout option of notarytool does not include the connection. Thus the alarm of
# perl stops each attempt after a time limit. macOS does not always have the timeout command.
NOTARY_ATTEMPTS=3
NOTARY_SECONDS=600
notarize() {
    local attempt
    for ((attempt = 1; attempt <= NOTARY_ATTEMPTS; attempt++)); do
        if perl -e 'alarm shift; exec @ARGV or die "exec: $!\n"' "$NOTARY_SECONDS" \
            xcrun notarytool submit "$1" --key "$TWINLEAD_NOTARY_KEY" --key-id "$TWINLEAD_NOTARY_KEY_ID" \
            --issuer "$TWINLEAD_NOTARY_ISSUER" --wait; then
            return 0
        fi
        echo "Notarization attempt $attempt of $NOTARY_ATTEMPTS failed: $(basename "$1")" >&2
    done
    return 1
}

# Staple the app before it goes into the disk image. The copy that the user installs then has its
# own ticket, and it opens without a network connection. Apple accepts an app only in an archive,
# so this step uses a temporary zip.
if [ "$NOTARIZE" = 1 ]; then
    UPLOAD="$BUILD/notarize-upload.zip"
    rm -f "$UPLOAD"
    ditto -c -k --keepParent "$APP" "$UPLOAD"
    notarize "$UPLOAD"
    rm -f "$UPLOAD"
    xcrun stapler staple "$APP"
fi

# The disk image shows the app and a link to the Applications folder. The user drags the app to the
# link to install it.
STAGE="$BUILD/dmg"
rm -rf "$STAGE"
mkdir -p "$STAGE"
ditto "$APP" "$STAGE/twinlead.app"
ln -s /Applications "$STAGE/Applications"

# ULMO is the LZMA format. It needs macOS 10.15 or later.
hdiutil create -volname "twinlead" -srcfolder "$STAGE" -ov -format ULMO "$DMG"
rm -rf "$STAGE"
if [ "$IDENTITY" != "-" ]; then
    codesign --force --timestamp --sign "$IDENTITY" "$DMG"
fi
if [ "$NOTARIZE" = 1 ]; then
    notarize "$DMG"
    xcrun stapler staple "$DMG"
fi

echo "App: $APP (macOS $MINIMUM or later)"
echo "Disk image: $DMG"
