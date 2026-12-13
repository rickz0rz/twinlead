# The build environment of the Linux build. Ubuntu 22.04 has an old glibc, so the result also
# runs on newer distributions, for example SteamOS.
#
#   docker build -t twinlead-linux packaging/linux
#   docker run --rm -v "$PWD":/src -w /src twinlead-linux scripts/build-desktop-deps.sh

FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential git pkg-config imagemagick ca-certificates curl file xz-utils nasm python3-pip \
        libcurl4-openssl-dev zlib1g-dev libass-dev libva-dev libdrm-dev libpulse-dev libasound2-dev \
        libgl-dev libegl-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
        libxext-dev libxss-dev libxpresent-dev libxkbcommon-dev libwayland-dev wayland-protocols libdbus-1-dev \
    && rm -rf /var/lib/apt/lists/*
# CMake 3.23 or newer for Borealis, and meson 1.3 or newer for mpv.
RUN pip3 install --no-cache-dir "cmake>=3.28,<4" "meson>=1.3" ninja
