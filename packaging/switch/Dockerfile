# The build environment of the Switch build: devkitPro with the libraries that the app uses.
#
#   docker build -t twinlead-switch packaging/switch
#   docker run --rm -v "$PWD":/src -w /src twinlead-switch scripts/build-switch-ffmpeg.sh
#
# CI keeps this image in the GitHub container registry. The tag of the image is a hash of this
# file, so CI downloads the packages of devkitPro again only when this file changes. To get newer
# packages, change the date on the next line.
#
# Packages of: 2026-12-14

FROM devkitpro/devkita64:latest
# switch-libmpv needs switch-libjpeg-turbo, but does not install it.
RUN dkp-pacman -Syu --noconfirm --needed switch-curl switch-glfw switch-libmpv switch-libjpeg-turbo \
        switch-ffmpeg dkp-toolchain-vars \
    && (yes | dkp-pacman -Scc > /dev/null || true)
