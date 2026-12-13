#!/bin/bash
# Builds the app for Linux and makes an AppImage.
#
# Run it in the container of packaging/linux/Dockerfile, after scripts/build-desktop-deps.sh:
#   docker run --rm -v "$PWD":/src -w /src twinlead-linux packaging/linux/make-appimage.sh
#
# Output: build_linux/twinlead-<arch>.AppImage
#
# The AppImage contains the libraries of build-deps/linux-<arch> (FFmpeg with the patches of the
# app, libplacebo and libmpv) and the other libraries that they need. It does not contain the
# libraries that each Linux system has, for example glibc, OpenGL and ALSA. It also does not
# contain libva: the libva of the system finds the VA-API drivers of the system.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
ARCH=$(uname -m)
DEPS="$ROOT/build-deps/linux-$ARCH"
BUILD="$ROOT/build_linux"
APPDIR="$BUILD/AppDir"

LINUXDEPLOY_VERSION=1-alpha-20251107-1
case "$ARCH" in
    x86_64) LINUXDEPLOY_SHA256=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d ;;
    aarch64) LINUXDEPLOY_SHA256=620095110d693282b8ebeb244a95b5e911cf8f65f76c88b4b47d16ae6346fcff ;;
    *) echo "No linuxdeploy for $ARCH." >&2; exit 1 ;;
esac

if [ ! -f "$DEPS/lib/libmpv.so" ]; then
    echo "There is no libmpv in $DEPS. Run scripts/build-desktop-deps.sh first." >&2
    exit 1
fi

cmake -S "$ROOT" -B "$BUILD" -G Ninja -DPLATFORM_DESKTOP=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$DEPS"
cmake --build "$BUILD"

# The app finds its resources in ../share/twinlead (see platform::findResources).
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/twinlead"
cp "$BUILD/twinlead" "$APPDIR/usr/bin/"
cp -r "$BUILD/resources" "$APPDIR/usr/share/twinlead/"

# The icon, as a 256x256 PNG.
convert "$ROOT/branding/twinlead-icon-1024.png" -resize 256x256 "$BUILD/twinlead.png"

TOOL="$BUILD/linuxdeploy-$ARCH.AppImage"
if [ ! -f "$TOOL" ] || [ "$(sha256sum "$TOOL" | cut -d' ' -f1)" != "$LINUXDEPLOY_SHA256" ]; then
    curl -fsSL -o "$TOOL" \
        "https://github.com/linuxdeploy/linuxdeploy/releases/download/$LINUXDEPLOY_VERSION/linuxdeploy-$ARCH.AppImage"
fi
if [ "$(sha256sum "$TOOL" | cut -d' ' -f1)" != "$LINUXDEPLOY_SHA256" ]; then
    echo "The checksum of $TOOL is not correct." >&2
    exit 1
fi
chmod +x "$TOOL"

cd "$BUILD"
# A container has no FUSE, so linuxdeploy extracts itself and runs.
export APPIMAGE_EXTRACT_AND_RUN=1
export LD_LIBRARY_PATH="$DEPS/lib"
export OUTPUT="twinlead-$ARCH.AppImage"
"$TOOL" --appdir "$APPDIR" \
    --desktop-file "$ROOT/packaging/linux/twinlead.desktop" \
    --icon-file "$BUILD/twinlead.png" \
    --exclude-library 'libva.so*' --exclude-library 'libva-*.so*' \
    --exclude-library 'libasound.so*' \
    --output appimage
echo "AppImage: $BUILD/$OUTPUT"
