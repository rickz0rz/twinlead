# Design: a port to Apple TV (tvOS)

Status: idea. Nothing is implemented. This document records a first study, so that the work can start later.

## Goal

Run twinlead on Apple TV as a tvOS app. The guide, On Now, the library and the player must operate as on the Switch. The Siri Remote must be sufficient for all functions. A game controller must also operate.

## Summary

The UI library already has a tvOS target. The fork of Borealis that the app uses builds for tvOS with SDL2 and OpenGL ES 3. Thus the port does not need a new platform layer, as the Wii U port does.

The core library and the app logic port with small changes. The largest parts of the work are these:

1. Build libmpv, FFmpeg (with the caption patches) and libcurl for tvOS.
2. Change the player to OpenGL ES.
3. Give the functions of the X, Y, +, L and R buttons to the Siri Remote.
4. Keep the settings in a store that tvOS does not delete.

## The platform

| Item | Apple TV 4K | Apple TV HD |
|---|---|---|
| Chip | A12 (2nd generation) or A15 (3rd generation) | A8 |
| Video decoder | H.264, HEVC. No MPEG-2. | H.264. No MPEG-2. |
| Output | Up to 2160p, HDR | 1080p |
| Graphics API | Metal. OpenGL ES 3 is deprecated, but it operates. | Same |
| Remote | Siri Remote: click pad, Back (Menu), TV, Play/Pause, volume | Same |
| Controllers | MFi, Xbox and PlayStation controllers | Same |

The CPU of an Apple TV 4K is much faster than the CPU of the Switch. Software decoding of broadcast MPEG-2 at 1080i must be easy. The A8 of the Apple TV HD is slower. It must be tested.

## How the Mac build runs now

- GLFW makes the window and reads the keyboard, the mouse and the controllers (`platforms/glfw`).
- NanoVG draws the UI with OpenGL 3. On a Mac, Apple's OpenGL runs on Metal.
- The desktop platform layer gives the fonts, the clock and the network state (`platforms/desktop`).
- The resources are files in a folder.
- libmpv draws the video with OpenGL into the same window. The UI draws over the video.

## How the fork builds for tvOS

`library/borealis/library/cmake/toolchain.cmake` has `PLATFORM_TVOS`. With it, the build makes these changes:

- SDL2 replaces GLFW. SDL2 controls the life cycle of the app and gives the input of the remote and the controllers.
- OpenGL ES 3 replaces OpenGL 3. NanoVG has a GLES 3 backend.
- libromfs puts the resources into the program, as on the Switch.
- An iOS toolchain file makes an Xcode project for device family 3 (Apple TV).

The desktop platform layer and the SDL platform layer already have code for tvOS (`#if defined(IOS) || defined(TVOS)`). The fork also has a Metal backend (`USE_METAL`). Use it only if OpenGL ES is not sufficient.

## What ports

### The core library

The core library is standard C++17. It uses libcurl and nlohmann/json. tvOS has no public libcurl, so the build must make one. Plex sign-in uses HTTPS. Thus libcurl needs a TLS library, for example Secure Transport, mbedTLS or OpenSSL.

### The app logic

The views, the guide, the themes and the touch code are Borealis code. They port without changes. These parts are only for the desktop, and they are already in `#ifdef` blocks:

- The keyboard key hints and the GLFW controller check (`app/src/ui/keys.cpp`).
- The test input (`TWINLEAD_TEST_INPUT`).
- The path of the macOS app (`platform::findResources`).

The tvOS build needs a profile, as the Steam Deck has. The profile gives the hint icons of the remote and the text "Apple TV" where the app names the device.

## What changes

### 1. The player

The player gives the OpenGL context of Borealis to the render API of libmpv (`MPV_RENDER_API_TYPE_OPENGL`). This API also accepts an OpenGL ES context, so the player code needs small changes. Some mpv options in `mpv_player.cpp` are for desktop OpenGL, for example `opengl-glfinish`. Each option must be examined.

libmpv and FFmpeg must be built for tvOS, with the patches in `patches/ffmpeg`. MPVKit and other projects build mpv for tvOS, so this is known to operate. Video decoding uses VideoToolbox for H.264 and HEVC, and the CPU for MPEG-2. Audio uses the AudioUnit output of mpv.

### 2. The remote

The Siri Remote has fewer buttons than a controller. The SDL2 of the fork must give these buttons:

| Remote | Button of the app |
|---|---|
| Click pad (swipe or press the edges) | D-pad |
| Click pad (press the center) | A |
| Back (Menu) | B |
| Play/Pause | Play and pause in the player |

The remote has no X, Y, +, -, L, R, ZL or ZR. These functions need another control:

| Function | Button now | On the remote |
|---|---|---|
| Watch the channel of the row | X | An item in the details screen. It is already there. |
| Filter | Y | An item at the top of the guide, or a long press on the channel column |
| Options and Settings | + | A long press on the center of the click pad |
| Tabs (On Now, Guide, Library, Settings) | L, R | Back from the guide goes to a tab bar at the top |
| Page up and page down in the guide | ZL, ZR | A fast swipe on the click pad |

The hints must show the remote when the last input was the remote, and the controller when the last input was a controller. The rule is the same as for the keyboard hints on the desktop. The remote hints show only the buttons of the remote: select, Back and the long press.

The Xbox and Windows app must use the same design for the Xbox Media Remote. The buttons below are from memory. Test them with a real remote, which the project has. The remote has OK, Back, a d-pad, View, Menu, play/pause and channel up and down, but no X, Y, LB, RB or triggers. These items are different on the Xbox:

- Menu opens Options. The long press is a second way to open Options.
- Channel up and down change the page in the guide, because the Xbox remote has no swipe.

Back from the guide changes the current behavior in both apps. Now, B on the Guide tab asks to close the app, and Up from the first row goes to the tab bar. If Back goes to the tab bar, the question to close the app moves to Back on the tab bar. The user must decide this.

### 3. Storage

On tvOS, an app has no permanent local file storage. tvOS can delete the files in the cache folder when it needs space. The settings must go into the user defaults of the app (NSUserDefaults). This store has a limit of about 500 KB, which is sufficient for `config.json`. The image cache can stay in the cache folder, because the app can download the images again.

### 4. Network and discovery

The app finds Channels DVR servers with its own mDNS code, which sends multicast packets. tvOS asks the user for the Local Network permission. The app must have `NSLocalNetworkUsageDescription` and `NSBonjourServices` in its Info.plist, as the macOS app has. On iOS, an app that sends its own multicast packets also needs the multicast entitlement from Apple. It is necessary to find out if tvOS has the same rule. If it does, the app can use the Bonjour API of the system instead.

## Screen and scale

An Apple TV shows 1080p or 2160p on a TV. The app must use the usual scale of Borealis, with a content size of 1280x720, as on the Switch. The fixed scale of the desktop (`Application::FIXED_SCALE`) must stay off, because text must be large on a TV.

## Distribution

tvOS has no sideloading. These are the possible ways to install the app:

- TestFlight, for test users. It needs the Apple Developer Program account of the project.
- The App Store. Apple reviews the app. The review can ask about the names Channels, Plex and Jellyfin. The README and the About screen already state that twinlead is not made or supported by these companies.
- Xcode, to a developer's own Apple TV.

## Size of the work

| Part | Size |
|---|---|
| Build of Borealis and the app for tvOS (SDL2, GLES 3, libromfs) | Small to medium |
| libmpv, FFmpeg and libcurl for tvOS | Medium to large |
| The player with OpenGL ES | Small |
| The remote: buttons, hints and new controls | Medium |
| Storage in the user defaults | Small |
| Discovery, permissions and the Xcode project | Small to medium |
| TestFlight and App Store | Medium |

## First step

Before other work, build the demo app of Borealis for the Apple TV simulator with `PLATFORM_TVOS`. The test must answer these questions:

- Does the fork build and start on tvOS without changes?
- Does SDL2 give the input of the Siri Remote (in the simulator: the remote window)?
- Is the frame rate of NanoVG with OpenGL ES at 60 fps on a real Apple TV?

If the demo app operates, build libmpv for tvOS and play one Channels DVR stream in a small test program.

## Open questions

- Does tvOS need the multicast entitlement for an app that sends its own mDNS packets?
- Is the A8 of the Apple TV HD fast enough for MPEG-2 at 1080i with deinterlacing?
- Does Apple accept an app that uses OpenGL ES, which is deprecated, in the App Store?
- Does the SDL2 of the fork give a long press on the click pad, or must the app measure the time?
- Must the app support the Top Shelf of the home screen, for example with the channels that are on now?
- Must Back from the guide go to the tab bar, in all the apps?
