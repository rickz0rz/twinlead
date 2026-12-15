# Design: a port to the Wii U

Status: idea. Nothing is implemented. This document records a first study, so that the work can start again later.

## Goal

Run twinlead on the Wii U as homebrew. Playback must be at an acceptable level: smooth video at 720p, with sound and captions. The guide and the other screens must operate as on the Switch.

## Summary

The core library ports with small changes. The UI library and the player do not port. Each needs new code for the graphics API of the Wii U. The largest risk is the video format of broadcast TV, not the code. The Wii U has no hardware MPEG-2 decoder, so the server must convert live TV to H.264.

## The platform

| Item | Wii U |
|---|---|
| CPU | 3 PowerPC 750 cores (Espresso), 1.24 GHz, big-endian |
| Memory for an app | About 1 GB |
| Graphics API | GX2. There is no OpenGL. |
| Video decoder | Hardware H.264 (`h264.rpl`). No hardware MPEG-2. |
| Toolchain | devkitPPC with `wut`, from devkitPro. The homebrew environment is Aroma. |
| Screens | The TV and the GamePad |

## What ports

### The core library

`core/` is C++ with curl and nlohmann JSON. It does not use Borealis or mpv. devkitPro has a curl package for the Wii U.

The Wii U is big-endian. The only parser of binary data in `core/` is the ATSC PSIP parser (`core/src/hdhomerun/psip.cpp`). It reads each value byte by byte (`u16`, `u32`), so the byte order of the CPU has no effect. The other parsers read JSON or XML.

Bonjour and SSDP discovery use sockets. The socket layer of the Wii U supports UDP multicast, but this needs a test.

### The app logic

The views, the configuration, the image cache, the theme files and the i18n files are mostly portable. `app/src` has about 18 `#ifdef __SWITCH__` blocks. Each needs a Wii U branch, for example for the paths on the SD card and for the network setup.

## What does not port

### 1. The UI library

Borealis draws with NanoVG. NanoVG uses OpenGL on desktop and deko3d on the Switch. Borealis has no Wii U platform, as far as is known.

The port needs these parts:

- A NanoVG backend for GX2. CafeGLSL can compile GLSL shaders on the Wii U at run time. Thus the backend can use shaders that are close to the shaders of the OpenGL backend.
- A Borealis platform for the Wii U: the video context, the input driver (GamePad, Pro Controller, Wiimote), the audio player and the font loader.

This is the largest part of the work.

### 2. The player

mpv has no Wii U port. Its render API needs OpenGL. Thus the Wii U needs a small player of its own:

1. FFmpeg reads the stream and separates the video, the audio and the captions. FFmpeg builds for big-endian PowerPC. The FFmpeg patch for the captions (`patches/ffmpeg`) also applies.
2. The hardware decoder (`h264.rpl`) decodes the H.264 video. Moonlight for the Wii U uses this decoder for game streaming, so the method is known to work.
3. A GX2 shader converts the decoded frames from YUV to RGB and draws them before the UI.
4. The audio API of the Wii U plays the decoded audio. FFmpeg decodes AC-3 and AAC in software. Audio needs much less CPU time than video.
5. The player draws the captions with NanoVG. On the other platforms, mpv draws them.

The player must have the same interface as `MpvPlayer`, so that the views do not change.

## Playback

### The video format

Most broadcast channels send MPEG-2 video, often at 1080i. The Wii U has no hardware MPEG-2 decoder. Software decoding on three 1.24 GHz cores without modern SIMD is possibly fast enough for SD channels. It is probably not fast enough for 720p or 1080i. This estimate is not measured.

The server must thus convert the video to H.264:

| Server | Conversion |
|---|---|
| Channels DVR | The HLS stream can convert the video, if the server has the hardware for it. The client already has an HLS stream format (`StreamFormat::Hls`). |
| Jellyfin | The device profile tells the server which formats the client can play. twinlead already sends a device profile. |
| Plex | The client profile tells the server which formats the client can play. |

The server must also deinterlace 1080i video, or the player must do it. Deinterlacing on the Wii U CPU is probably too slow. Thus the server must give progressive video at 720p.

Recordings on a Channels DVR server are also usually MPEG-2. They need the same conversion.

### Expected result

With 720p H.264 from the server and hardware decoding, playback is probably acceptable. SD channels can possibly play without conversion, with software decoding.

## The GamePad

The GamePad is a second screen. The Wii U port can show the guide on the GamePad while the video plays on the TV. No other platform can do this. It is related to the idea of a video preview in the guide.

## Size of the work

| Part | Size |
|---|---|
| The core library and the app logic | Small |
| The Borealis platform and the NanoVG backend for GX2 | Large |
| The player with GX2 and hardware H.264 | Medium to large |
| Server profiles for H.264 | Small |

## First step

Before other work, make a small test program. It must play the HLS stream of a Channels DVR channel on the TV, with FFmpeg and the hardware H.264 decoder. The test must measure these items:

- The frame rate at 720p.
- The CPU time of the audio decoder.
- The time until the first frame.
- Whether SD MPEG-2 plays in software at full frame rate.

If the test plays smoothly, the rest of the port is a large job, but no new research is necessary.

## Open questions

- Is a Wii U platform for Borealis available from another project?
- Does the hardware decoder accept 1080p, or only 720p?
- Does UDP multicast operate for Bonjour and SSDP discovery?
- How much memory does the image cache get?
- Must the GamePad show the guide, the TV, or both?
