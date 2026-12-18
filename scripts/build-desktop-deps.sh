#!/bin/bash
# Builds FFmpeg, libplacebo and libmpv for the desktop builds of the app (Linux and macOS).
#
# FFmpeg gets the patches in patches/ffmpeg, the same patches as the Switch build. The FFmpeg of a
# Linux distribution or of Homebrew does not have them, and then the captions of some channels show
# as broken text. mpv needs a newer libplacebo than most distributions have, so the script builds it
# too.
#
# Usage: scripts/build-desktop-deps.sh
# Output: build-deps/linux-<arch> or build-deps/macos-<arch> (include, lib, lib/pkgconfig)
#
# The script needs meson 1.3 or newer, ninja, git and the libraries that mpv uses.
#   Linux: also nasm and the -dev packages in packaging/linux/Dockerfile.
#   macOS: Homebrew with the libraries of mpv
#          ("brew install meson ninja pkgconf libass uchardet zimg jpeg-turbo little-cms2").
# It does nothing when the output is up to date with this script and the patches.

set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEPS="$ROOT/build-deps"
case "$(uname -s)" in
Linux) OS=linux ;;
Darwin) OS=macos ;;
*)
    echo "This script builds for Linux and macOS only." >&2
    exit 1
    ;;
esac
PREFIX="$DEPS/$OS-$(uname -m)"
# The oldest macOS that the app supports. packaging/macos/make-app.sh uses the same value.
if [ "$OS" = macos ]; then
    export MACOSX_DEPLOYMENT_TARGET=26.0
fi
WORK="$DEPS/$OS-src-$(uname -m)"

FFMPEG_VERSION=7.1
FFMPEG_SHA256=40973d44970dbc83ef302b0609f2e74982be2d85916dd2ee7472d30678a7abe6
LIBPLACEBO_TAG=v7.387.0
LIBPLACEBO_COMMIT=275f7dea27924cdd34ab2e6c20e448b6bc4fab65
MPV_TAG=v0.42.0
MPV_COMMIT=b0841e8c4d156b8403dc1876c4cbd9011eb583f3

sha256() {
    if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi
}

# The stamp records the inputs of the build. A change of the script or a patch makes a new build.
STAMP_TEXT=$(cat "$0" "$ROOT"/patches/ffmpeg/*.patch | (command -v sha256sum >/dev/null && sha256sum || shasum -a 256) | cut -d' ' -f1)
if [ -f "$PREFIX/.stamp" ] && [ "$(cat "$PREFIX/.stamp")" = "$STAMP_TEXT" ]; then
    echo "The libraries are up to date: $PREFIX"
    exit 0
fi

# Clones a tag with its submodules, and stops when the tag is not on the expected commit.
clone() {
    local url=$1 tag=$2 commit=$3 dir=$4
    rm -rf "$dir"
    git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$tag" --recurse-submodules --shallow-submodules "$url" "$dir"
    if [ "$(git -C "$dir" rev-parse HEAD)" != "$commit" ]; then
        echo "The tag $tag of $url is not on commit $commit." >&2
        exit 1
    fi
}

mkdir -p "$WORK"
rm -rf "$PREFIX"
# The libraries of this build come before the libraries of the system, for example the FFmpeg of
# Homebrew.
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)

# FFmpeg, with the patches of this project.
TARBALL="$WORK/ffmpeg-$FFMPEG_VERSION.tar.xz"
if [ ! -f "$TARBALL" ] || [ "$(sha256 "$TARBALL")" != "$FFMPEG_SHA256" ]; then
    echo "Download FFmpeg $FFMPEG_VERSION"
    curl -fsSL "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" -o "$TARBALL.part"
    mv "$TARBALL.part" "$TARBALL"
fi
if [ "$(sha256 "$TARBALL")" != "$FFMPEG_SHA256" ]; then
    echo "The checksum of $TARBALL is not correct." >&2
    exit 1
fi
rm -rf "$WORK/ffmpeg-$FFMPEG_VERSION"
tar -xJf "$TARBALL" -C "$WORK"
(
    cd "$WORK/ffmpeg-$FFMPEG_VERSION"
    for file in "$ROOT"/patches/ffmpeg/*.patch; do
        echo "Apply $(basename "$file")"
        patch -Np1 -i "$file"
    done
    # The app plays streams. It does not encode or write files, and it does not need the programs.
    # On Linux, VA-API decodes the video. On macOS, VideoToolbox does, and FFmpeg finds it.
    # On macOS, FFmpeg also finds the X11 libraries of Homebrew and links all its libraries to
    # them. The app does not use X11, so the macOS build disables X11.
    platform_options=()
    if [ "$OS" = linux ]; then
        platform_options=(--enable-vaapi)
    else
        platform_options=(--disable-xlib --disable-libxcb)
    fi
    ./configure --prefix="$PREFIX" --enable-gpl --enable-shared --disable-static \
        --disable-programs --disable-doc --disable-debug \
        --disable-encoders --disable-muxers --disable-outdevs --disable-indevs \
        ${platform_options[@]+"${platform_options[@]}"}
    make -j"$JOBS"
    make install
)

# libplacebo, with OpenGL only.
clone https://code.videolan.org/videolan/libplacebo.git "$LIBPLACEBO_TAG" "$LIBPLACEBO_COMMIT" "$WORK/libplacebo"
meson setup "$WORK/libplacebo/build" "$WORK/libplacebo" --prefix="$PREFIX" --libdir=lib --buildtype=release \
    -Dvulkan=disabled -Dopengl=enabled -Dd3d11=disabled -Dglslang=disabled -Dshaderc=disabled \
    -Dlcms=disabled -Ddovi=disabled -Dlibdovi=disabled -Dunwind=disabled -Dxxhash=disabled \
    -Ddemos=false -Dtests=false -Dbench=false -Dfuzz=false
meson install -C "$WORK/libplacebo/build"

# libmpv. The app uses the render API of libmpv, so mpv needs no window, no player program and
# no scripts. On macOS, the Cocoa code of mpv needs its Swift part, and the Swift part needs Vulkan.
# Without Cocoa, the macOS build decodes in software. That is sufficient for a test build.
if [ "$OS" = linux ]; then
    mpv_options=(-Dpulse=enabled -Dalsa=enabled -Dvaapi=enabled)
else
    mpv_options=(-Dcoreaudio=enabled -Dcocoa=disabled -Dswift-build=disabled -Dx11=disabled)
fi
clone https://github.com/mpv-player/mpv.git "$MPV_TAG" "$MPV_COMMIT" "$WORK/mpv"
meson setup "$WORK/mpv/build" "$WORK/mpv" --prefix="$PREFIX" --libdir=lib --buildtype=release \
    -Dlibmpv=true -Dcplayer=false -Dtests=false -Dfuzzers=false -Dbuild-date=false \
    -Dlua=disabled -Djavascript=disabled -Dcplugins=disabled \
    -Dlibarchive=disabled -Dlibbluray=disabled -Ddvdnav=disabled -Dcdda=disabled -Ddvbin=disabled \
    -Drubberband=disabled -Dvapoursynth=disabled -Dvulkan=disabled -Dshaderc=disabled -Dspirv-cross=disabled \
    -Dsdl2-audio=disabled -Dsdl2-video=disabled -Dsdl2-gamepad=disabled \
    -Dmanpage-build=disabled -Dhtml-build=disabled -Dpdf-build=disabled \
    "${mpv_options[@]}"
meson install -C "$WORK/mpv/build"

echo "$STAMP_TEXT" >"$PREFIX/.stamp"
echo "Libraries: $PREFIX"
