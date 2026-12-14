<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="branding/twinlead-logo-color-on-dark.svg">
    <img src="branding/twinlead-logo-color-on-light.svg" alt="twinlead" width="320">
  </picture>
</p>

# twinlead

twinlead is an unofficial client for Channels DVR. It can also show the live TV of a Jellyfin server or a Plex Media Server. It runs on the Nintendo Switch, the Steam Deck and Linux. The UI uses [Borealis](https://github.com/xfangfang/borealis), the same UI library as Switchfin. The app also builds for macOS, so you can test it without a Switch.

The name of the app is "twinlead", with a lowercase "t". Use this spelling in all text, also at the start of a sentence and in a title.

twinlead is not made by Fancy Bits, LLC, the developer of Channels DVR, and Fancy Bits does not support it. Report problems with twinlead in the [issues of this project](https://github.com/rickz0rz/twinlead/issues), not to Fancy Bits. Channels and Channels DVR are trademarks of Fancy Bits, LLC.

twinlead is not made by Plex, Inc., and Plex does not support it. Plex is a trademark of Plex, Inc.

twinlead is not made by the Jellyfin project, and Jellyfin does not support it.

The name comes from twin-lead cable, the flat two-wire cable that connected TV antennas to TV sets.

## Status

The app shows the guide of a Channels DVR server. Select a channel to watch it. Select a program to see its details. Press − to watch recordings. The player uses [mpv](https://mpv.io/).

## Folders

| Folder | Contents |
|---|---|
| `app/` | The app: views, activities, the player and the configuration. |
| `core/` | The core library: the HTTP layer, the models, and the clients for Channels DVR, Jellyfin and Plex, and the ATSC guide parser. It does not use Borealis. |
| `resources/` | XML layouts and text for the app. The build adds the Borealis resources that the app needs. |
| `patches/ffmpeg/` | Patches for FFmpeg. The Switch build uses an FFmpeg with these patches. |
| `resources-desktop/` | Open fonts for the desktop builds, made with `scripts/make-fonts.py`. |
| `packaging/linux/` | The build container, the AppImage script and the desktop entry of the Linux build. |
| `scripts/` | Scripts for the build: the fonts and the patched FFmpeg. |
| `branding/` | The twinlead logo and icon, as SVG files. The icons and the logos in `resources/` are made from them. |
| `tests/fixtures/` | JSON responses from a real server, for the tests. |
| `library/borealis/` | Borealis, as a git submodule. |
| `docs/channels-dvr-api.md` | The endpoints of the Channels DVR API. |
| `docs/design/` | Design documents for changes that are not implemented yet. |

## Install on the Switch

1. Download `twinlead.zip` from the latest release on the [releases page](https://github.com/rickz0rz/twinlead/releases).
2. Extract the zip at the root of the SD card. The NRO goes to `/switch/twinlead/twinlead.nro`.
3. Start the app from the homebrew menu.

Before version 0.3.0, the app had the name "channels-switch". If you have the old version, delete the `/switch/channels-switch` folder. At its first start, twinlead moves the settings from `/config/channels-switch/config.json` to `/config/twinlead/config.json`.

Start the homebrew menu from a game (hold R while the game starts), not from the album. In applet mode, the app has less memory and fewer network connections.

## Get the source

```sh
git clone --recurse-submodules <url>
```

If you cloned without submodules, run this command:

```sh
git submodule update --init --recursive --depth 1
```

## Build for macOS

Install the tools and the libraries that mpv uses:

```sh
brew install meson ninja libass
```

Build FFmpeg, libplacebo and libmpv. FFmpeg gets the patches in `patches/ffmpeg`, the same as in the Switch build. The build takes some minutes. The result goes to `build-deps/macos-<arch>`. The script does nothing when the result is up to date.

```sh
scripts/build-desktop-deps.sh
```

The macOS libmpv has no Cocoa code, because that code needs Vulkan. Thus the macOS build decodes the video in software.

Then build:

```sh
cmake -B build -DPLATFORM_DESKTOP=ON
cmake --build build -j
cd build && ./twinlead
```

Run the app from the build folder. It reads its resources from `./resources`.

CMake uses the libmpv in `build-deps/macos-<arch>` when it exists. Without it, CMake uses the libmpv of Homebrew (`brew install mpv`) and shows a warning. The FFmpeg of Homebrew does not have the patches, so the captions of some channels show as broken text.

If the display of the Mac is asleep, the app stops at start. GLFW finds no monitor and Borealis does not check for this. Wake the display first.

## Build for the Switch

Install the devkitPro packages:

```sh
sudo dkp-pacman -S switch-dev switch-curl switch-glfw switch-libmpv switch-libjpeg-turbo switch-ffmpeg dkp-toolchain-vars
```

The `switch-libmpv` package needs `switch-libjpeg-turbo`, but it does not install it.

Build FFmpeg with the patches in `patches/ffmpeg`. The script uses the same FFmpeg release, devkitPro patches and settings as the `switch-ffmpeg` package. It puts the result in `build-deps/ffmpeg-switch`. The build takes some minutes. The script does nothing when the result is up to date.

```sh
export DEVKITPRO=/opt/devkitpro
scripts/build-switch-ffmpeg.sh
```

The patch makes the caption decoder use field 1 (CC1). Without it, the captions of some channels show as broken text. To build with the FFmpeg of devkitPro, add `-DUSE_STOCK_FFMPEG=ON` to the `cmake` command.

Then build the app:

```sh
cmake -B build_switch -DPLATFORM_SWITCH=ON
cmake --build build_switch -j
```

The result is `build_switch/twinlead.nro`. Copy it to `sdmc:/switch/twinlead/` on the SD card.

### Build for the Switch in Docker

You can also build in the container that CI uses. The container has devkitPro and the libraries, so you do not install them.

```sh
docker build -t twinlead-switch packaging/switch
docker run --rm -v "$PWD":/src -w /src -e DEVKITPRO=/opt/devkitpro twinlead-switch scripts/build-switch-ffmpeg.sh
docker run --rm -v "$PWD":/src -w /src twinlead-switch bash -c "cmake -B build_switch -DPLATFORM_SWITCH=ON && cmake --build build_switch -j"
```

CI keeps the Switch and Linux containers in the GitHub container registry. CI makes a new container only when its Dockerfile changes. To get newer devkitPro packages, change the date in `packaging/switch/Dockerfile`.

The icon of the Switch menu is `resources/icon.jpg`, a 256x256 JPEG made from `branding/twinlead-icon-1024.png`.

## Build for Linux and the Steam Deck

The Linux build is an AppImage. It also runs on the Steam Deck. The build runs in a Docker container with Ubuntu 22.04, so the AppImage also runs on systems with an older glibc.

1. Make the build container:

   ```sh
   docker build -t twinlead-linux packaging/linux
   ```

2. Build FFmpeg, libplacebo and libmpv. FFmpeg gets the patches in `patches/ffmpeg`, the same as in the Switch build. The build takes some minutes. The result goes to `build-deps/linux-<arch>`.

   ```sh
   docker run --rm -v "$PWD":/src -w /src twinlead-linux scripts/build-desktop-deps.sh
   ```

3. Build the app and the AppImage:

   ```sh
   docker run --rm -v "$PWD":/src -w /src twinlead-linux packaging/linux/make-appimage.sh
   ```

The result is `build_linux/twinlead-<arch>.AppImage`. On a Mac with Apple silicon, Docker builds for aarch64. Add `--platform linux/amd64` to the `docker` commands to build for x86_64, for example for the Steam Deck.

The AppImage does not contain libva and ALSA. The app uses the libraries of the system, because they find the drivers of the system.

### Install on the Steam Deck

1. In Desktop Mode, download `twinlead-x86_64.AppImage` from the latest release.
2. Open the properties of the file and make it executable, or run `chmod +x twinlead-x86_64.AppImage`.
3. In Steam, select "Add a Non-Steam Game" and select the AppImage. Then the app is also in Game Mode.

### Profiles

The app selects a profile for the device:

| Profile | Device | Fonts and button icons | Window |
|---|---|---|---|
| `switch` | The Switch and the macOS build | The fonts of the Switch | 1280x720 |
| `deck` | A Steam Deck | Open fonts, with the buttons of the Steam Deck | Full screen, 1280x800 |
| `desktop` | Linux on another computer | Open fonts, with the buttons of the Steam Deck | 1280x720 |

The app finds a Steam Deck from the board values in `/sys/class/dmi/id`. The `TWINLEAD_PROFILE` environment variable (`switch`, `deck` or `desktop`) replaces the profile. For example, `TWINLEAD_PROFILE=deck ./twinlead` on macOS shows the UI of the Steam Deck in a 1280x800 window.

The text that is different on each device is in `resources/i18n/<locale>/<profile>.json`, for example the title of the app.

The fonts of Borealis are the fonts of the Switch, and they belong to Nintendo. Thus only the macOS test build uses them. The other desktop builds use the fonts in `resources-desktop/font`. `scripts/make-fonts.py` makes them from Noto Sans. The button icons use the same code points as the Switch icons, so the text needs no changes. The fonts are under the SIL Open Font License 1.1 (`resources-desktop/licenses`).

## Select the server

At the first start, the app shows the "Choose a Server" screen. Select the type of server.

For a Channels DVR server, select "Channels DVR Server". The screen lists the Channels DVR servers that the app finds on the local network with Bonjour. Select a server, or select "Enter Address" and type the address of the server, for example `192.0.2.10` or `dvr.local:9000`. The app adds `http://` and the port 8089 when they are not in the address.

For a Jellyfin server with Live TV, select "Jellyfin". The screen lists the Jellyfin servers that the app finds on the local network. Select a server, or select "Enter Address" and type its address. The app adds `http://` and the port 8096 when they are not in the address. Then the app shows a Quick Connect code. On a device that is signed in to Jellyfin, open your profile, select "Quick Connect" and enter the code. If Quick Connect is off on the server, select "Sign In with Password". The password shows on the screen while you type it. With a Jellyfin server, the app has the guide and live TV. It does not have the recordings, the recording buttons or the favorites.

For a Plex Media Server with Live TV, select "Plex Media Server". The app shows a code. On a phone or a computer, go to https://plex.tv/link and enter the code. Then select the server. With a Plex server, the app has the guide and live TV. It does not have the recordings, the recording buttons or the favorites.

The app saves the server only when the server answers. To change the server later, press + in the guide and select "Change Server".

On macOS, the search needs the Local Network permission. macOS asks for it the first time the app searches. If the app starts from a terminal, macOS asks for the permission of the terminal app. Ryujinx can also search, but only when it starts from Finder or with `open`.

## Configuration

The app saves the server in a JSON file:

- Switch: `sdmc:/config/twinlead/config.json`
- macOS and Linux: `~/.config/twinlead/config.json`

```json
{
  "server_url": "http://192.0.2.10:8089",
  "server_name": "Living Room",
  "theme": "purple",
  "guide_filter": "hd",
  "caption_style": "outline",
  "log_file": "sdmc:/config/twinlead/twinlead.log"
}
```

For a Plex server, the file also has `server_type` (`plex`), `server_token` and `plex_client_id`. Plex lineups can have channel numbers such as `002`. The guide shows `2`, as Channels DVR does. Set `plex_channel_zeros` to `true` to show `002`. `server_token` gives access to the Plex server. The file is not encrypted, also on the SD card of the Switch. Do not share the file. To remove the access, go to the device list of your Plex account and remove the twinlead device.

For a Jellyfin server, the file has `server_type` (`jellyfin`), `server_token`, `server_user` and `jellyfin_device_id`. `server_token` gives access to the Jellyfin server. To remove the access, go to the Devices page of the Jellyfin dashboard and remove the twinlead device.

The app writes `server_url`, `server_name`, `server_type`, `server_token`, `server_user`, `plex_client_id`, `jellyfin_device_id`, `plex_channel_zeros`, `theme`, `guide_filter` and `caption_style`. When it writes them, it keeps the other values. The other values are optional.

The theme is `purple` (the default), `dark`, `light`, `mediacenter7` or `system`. With `system`, the app uses the dark or the light theme of the Switch or of macOS, as the setting is when the app starts. To change the theme in the app, press + in the guide and select "Theme". The player always has dark panels, because they show on the video.

### Custom themes

You can add your own themes. Put a theme file in the `themes` folder next to `config.json`:

- Switch: `sdmc:/config/twinlead/themes/`
- macOS and Linux: `~/.config/twinlead/themes/`

The file name without `.json` is the id of the theme. The theme menu shows the `name` of the file. A theme can extend a built-in theme and change only some values:

```json
{
  "name": "Ocean",
  "extends": "dark",
  "colors": {
    "background": "#0A2A6B",
    "program_now": "#123A7ACC",
    "cell_border": "#3E6CC0"
  },
  "guide": { "corner_radius": 0, "border_width": 1 }
}
```

Colors are `#RRGGBB` or `#RRGGBBAA`. A theme can also set a backdrop gradient and the arrangement of the guide. The built-in themes in [`resources/themes`](resources/themes) show all the keys. `mediacenter7.json` uses each option. [`docs/design/themes.md`](docs/design/themes.md) gives the full format. When a theme file has an error, the theme menu shows "(error)" after its name. Select it to see the error. To see the changes to a theme file, select the theme again in the theme menu.

On macOS, the `-s <url>` argument and the `TWINLEAD_SERVER` environment variable replace the saved server for one run. They do not change the file.

Other arguments:

| Argument | Function |
|---|---|
| `-d` | Show debug messages in the log. |
| `-o <file>` | Write the log to a file. |
| `-v` | Show the Borealis debug view. |
| `-p <url>` | Open the player with this stream at start. |

## Image cache

The app keeps the channel logos and the program images on the disk. Thus the next start does not download them again.

- Switch: `sdmc:/switch/twinlead/cache/images`
- macOS: `~/Library/Caches/twinlead/images`
- Linux: `$XDG_CACHE_HOME/twinlead/images`, or `~/.cache/twinlead/images`

The app keeps each image at the size that it shows. It makes a large image smaller before it keeps it, for example a custom channel logo from another server.

A Gracenote image stays in the cache until the cache is full. A new Gracenote image gets a new URL, so a file in the cache does not become incorrect. An image from another server can change, so the app downloads it again after 7 days. When the download fails, the app shows the old image.

When the files use more than 100 MB, the app deletes the oldest files at start. To delete all the files, press + in the guide and select "Clear Image Cache".

## Controls

On macOS, use these keys for the buttons of the Switch. A game controller also works.

| Button | Key |
|---|---|
| A | Enter |
| B | Escape |
| + | = (or + on the keypad) |
| − | - (or - on the keypad) |
| X, Y, L, R | X, Y, L, R |
| D-pad | Arrow keys |

The keys for +, −, X, Y, L and R do not operate in the text dialog, for example when you enter a server address.

In the guide:

| Button | Function |
|---|---|
| D-pad | Move in the guide. Left from the first program goes to the channel. |
| A | On a channel: show the channel screen. On a program: show its details. |
| X | Watch the channel of the focused row. |
| L, R | Go up or down one page. |
| Y | Open the Filter menu. |
| − | Open the recordings. |
| + | Open the Options menu: get the guide again, change the server, select the theme, or show the About screen. With a Plex server, "Channel Numbers" changes the channel numbers between "2" and "002". |
| B | Exit the app. The app asks first. |

A red dot in the guide shows a program that the server records. A red ring shows an airing that a pass skips.

The Filter menu (Y) selects the channels that the guide shows. The name of the filter is above the channel column. The app keeps the filter when it closes.

| Filter | Channels |
|---|---|
| All Channels | All channels that are not hidden. |
| HD Channels, SD Channels | The channels that the server marks as HD, or the other channels. |
| Favorite Channels | The channels that the server marks as favorites. To add or remove a favorite, use the channel screen. The other Channels apps use the same favorites. |
| Movies, Sports, News, Kids, Drama | The channels that show a program of the category now. The rules are the same as in the guide of the web UI of the server. Drama also uses the genres of the program. The app selects the channels when the filter changes and when it gets the guide. |
| A channel collection | The channels of the collection, in the order of the collection. The menu shows the channel collections of the server after the other filters. |

In the settings file, `guide_filter` is `all`, `hd`, `sd`, `favorites`, `movies`, `sports`, `news`, `kids`, `drama`, or `collection:<slug>` for a channel collection.

The channel screen shows the logo and the names of the channel:

| Button | Function |
|---|---|
| Watch Channel | Watch the channel. |
| Add to Favorites, Remove from Favorites | Change the favorite value of the channel on the server. |
| Collections | Add the channel to a channel collection of the server, or remove it. The button shows only when the server has channel collections. |

In the details of a program:

| Button | Function |
|---|---|
| Watch Live, Watch Channel | Watch the channel of the program. The label is "Watch Live" when the program is on now. |
| Record | Schedule a recording of this airing. The recording has no padding. |
| Cancel Recording | Delete the scheduled recording. When the recording has started, the button is "Stop Recording", and the app asks first. |
| Skip Recording | For an airing that a pass records: do not record this airing. The pass continues. "Record" undoes the skip. |
| Create Pass | Make a series pass: record new episodes, or record all episodes. |
| Remove Pass | Delete the series pass. The server also cancels the scheduled recordings of the pass. The app asks first. |

In the recordings:

The first entry is "Upcoming" when the server has scheduled recordings. It lists them, the earliest first. Press A on a recording to see its details. There you can cancel it, or skip an airing of a pass.

| Button | Function |
|---|---|
| D-pad | Move in the list. Right goes from a show to its episodes. |
| A | On a show: go to its episodes. On an episode: play it from the saved position. |
| X | Play the episode from the start. |
| L, R | Go up or down one page. |
| Y | Get the recordings again. |
| + | Open the Options menu. On an episode: mark it as watched or unwatched, or move it to the trash. On a show: move its watched episodes to the trash. |
| B | Go back to the guide. |

In the player:

| Button | Function |
|---|---|
| A | Pause or continue. |
| B | Close the player. |
| + | Show the time bar and the program information. Press + again to open the options: captions, caption style, audio track, technical info and the commercial skip. |
| X | Skip the commercial break, while the prompt shows. |
| Up, down | Go to the next or the previous channel. For a recording, show the time bar. |
| Left, right | Go back 10 seconds or forward 30 seconds. This works only for recordings. |

The progress bar of a recording shows the commercial breaks in yellow. The player skips a break when playback goes into it. To watch a break, seek into it, or set "Commercial Skip" to Off in the options. With "Commercial Skip" off, a prompt shows for 10 seconds when a break starts. Press X to skip the break.

The caption style is "Outline" (white text with a black outline, the default) or "Background" (white text on a black box for each line, as on a TV). The app keeps the style in `caption_style` (`outline` or `background`).

The captions use the Noto Sans Mono font. The font is in `resources/captions`, and its license (SIL Open Font License 1.1) is in `resources/licenses`.

The player saves the watch position of a recording to the server each 10 seconds, and when it closes. When less than 2 minutes remain, it marks the recording as watched. Thus the other Channels apps continue at the same position. "Mark Unwatched" also sets the position to the start.

Before a delete, the app asks for confirmation. Cancel has the focus. A deleted recording goes to the trash of the server. The web UI of the server can restore it.

## Builds and releases

GitHub Actions builds the app with `.github/workflows/build.yml`:

- Each push and pull request runs the tests of the client library, builds the Switch NRO and builds the Linux AppImage. The NRO, the zip and the AppImage are artifacts of the run.
- A tag `v<version>` also makes a GitHub release with `twinlead.nro`, `twinlead.zip` and `twinlead-x86_64.AppImage`.
- The Switch build and the Linux build run in containers. CI keeps the containers in the GitHub container registry. A run downloads the container and does not install packages. CI makes a new container only when its Dockerfile changes.

To make a release:

1. Set `VERSION_MAJOR`, `VERSION_MINOR` and `VERSION_ALTER` in `CMakeLists.txt`.
2. Commit the change and push it.
3. Push a tag with the same version, for example `git tag v0.1.0 && git push origin v0.1.0`.

The release job stops when the tag and `CMakeLists.txt` have different versions.

To make a pre-release for testers, add a suffix to the tag, for example `v0.3.0-beta.1`. The version in `CMakeLists.txt` is the version without the suffix. The release job marks the release as a pre-release, so the latest release does not change.

## Test with button input on macOS

The `TWINLEAD_TEST_INPUT` environment variable presses buttons after the start. Use it to test screens without a controller. The value is a list of `up`, `down`, `left`, `right`, `a`, `b`, `x`, `y`, `lb`, `rb`, `plus`, `minus` and `wait`. The first button comes after 5 seconds. Each other button comes 0.5 seconds later. `wait` adds 1 second.

```sh
TWINLEAD_TEST_INPUT="down,down,right,a" ./twinlead -s http://<server>:8089
```

## Test in Ryujinx

Ryujinx can run the app, but it has two limits for the player:

- Its NVDEC emulation cannot decode MPEG-2. Set `"hwdec": "no"` in the configuration to use software decoding.
- Version 1.4.0 stops with an error in its socket code when FFmpeg reads an HTTP stream. To test the player, copy a stream to the SD card and set `play_url` to its path, for example `/config/twinlead/test.ts`.

## Test the core library

```sh
cmake -S core -B build-tests -DTWINLEAD_BUILD_TESTS=ON
cmake --build build-tests -j
ctest --test-dir build-tests
```

The build also makes `twinlead_probe`. It reads a live server and prints the time of each request:

```sh
./build-tests/twinlead_probe http://<server>:8089
```

To list the servers that the Bonjour search finds:

```sh
./build-tests/twinlead_probe --discover
```
