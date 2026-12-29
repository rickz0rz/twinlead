# Development

This document is for people who change the code of twinlead. To build the app, see the README.

## Folders

| Folder | Contents |
|---|---|
| `app/` | The app: views, activities, the player and the configuration. |
| `core/` | The core library: the HTTP layer, the models, and the clients for Channels DVR, Jellyfin and Plex, and the ATSC guide parser. It does not use Borealis. |
| `resources/` | XML layouts and text for the app. The build adds the Borealis resources that the app needs. |
| `patches/borealis/` | Patches for Borealis. CMake applies them to the submodule in `library/borealis`. |
| `patches/ffmpeg/` | Patches for FFmpeg. The Switch build uses an FFmpeg with these patches. |
| `resources-desktop/` | Open fonts for the desktop builds, made with `scripts/make-fonts.py`. |
| `packaging/linux/` | The build container, the AppImage script and the desktop entry of the Linux build. |
| `scripts/` | Scripts for the build: the fonts and the patched FFmpeg. Also the demo server with made-up data for screenshots and tests (`scripts/demo-server`). |
| `branding/` | The twinlead logo and icon, as SVG files. The icons and the logos in `resources/` are made from them. |
| `tests/fixtures/` | JSON responses from a real server, for the tests. |
| `library/borealis/` | Borealis, as a git submodule. |
| `docs/channels-dvr-api.md` | The endpoints of the Channels DVR API. |
| `docs/design/` | Design documents for changes that are not implemented yet. |
| `docs/screenshots/` | Screenshots for the README. They show made-up channels and programs from a test server, not a real lineup. |

## Profiles

The app selects a profile for the device:

| Profile | Device | Fonts and button icons | Window |
|---|---|---|---|
| `switch` | The Switch and the macOS build | The fonts of the Switch | 1280x720 |
| `deck` | A Steam Deck | Open fonts, with the buttons of the Steam Deck | Full screen, 1280x800 |
| `desktop` | Linux on another computer | Open fonts, with the buttons of the Steam Deck | 1280x720 |

The app finds a Steam Deck from the board values in `/sys/class/dmi/id`. The `TWINLEAD_PROFILE` environment variable (`switch`, `deck` or `desktop`) replaces the profile. For example, `TWINLEAD_PROFILE=deck ./twinlead` on macOS shows the UI of the Steam Deck in a 1280x800 window.

The text that is different on each device is in `resources/i18n/<locale>/<profile>.json`, for example the title of the app.

The fonts of Borealis are the fonts of the Switch, and they belong to Nintendo. Thus only the macOS test build uses them. The other desktop builds use the fonts in `resources-desktop/font`. `scripts/make-fonts.py` makes them from Noto Sans. The button icons use the same code points as the Switch icons, so the text needs no changes. The fonts are under the SIL Open Font License 1.1 (`resources-desktop/licenses`).

## Command-line arguments

The `-s <url>` argument and the `TWINLEAD_SERVER` environment variable replace the saved server for one run. They do not change the file.

Other arguments:

| Argument | Function |
|---|---|
| `-d` | Show debug messages in the log. |
| `-o <file>` | Write the log to a file. |
| `-v` | Show the Borealis debug view. |
| `-p <url>` | Open the player with this stream at start. |

## Test on macOS

If the display of the Mac is asleep, the app stops at start. GLFW finds no monitor and Borealis does not check for this. Wake the display first.

On the desktop, a window that is larger than 1280x720 shows more content, not larger content (`patches/borealis/fixed-scale.patch`). A smaller window makes the content smaller. The Steam Deck profile keeps the usual scale. To test a large screen, set `TWINLEAD_FULLSCREEN=1`. The app then starts in full screen.

To test without a real server, use the demo server in `scripts/demo-server`. It has made-up channels, recordings, search results, padding and disk space. It also opens the event stream. Use it for the screenshots in `docs/screenshots`.

The demo server has options and test paths for measurements:

- `--extra-channels N` adds made-up channels, and `--hours H` makes the guide longer. Use them to measure memory with a large lineup.
- `--log-requests` prints the path of each GET request and a line for each new connection. Use it to count the requests and the connections of a screen.
- `--keep-alive` uses HTTP/1.1, so the app can use a connection again. Without it, the server closes each connection after one answer.
- `GET /test/events?type=jobs.created&count=10&interval_ms=100` sends events to the open event streams.
- `GET /test/delay?path=/api/v1/episodes&seconds=3` makes the answers for a path wait. Send 0 seconds to stop it. A screenshot shows only the window content, without the title bar.

## Test with button input

The `TWINLEAD_TEST_INPUT` environment variable presses buttons after the start. Use it to test screens without a controller. The value is a list of `up`, `down`, `left`, `right`, `a`, `b`, `x`, `y`, `lb`, `rb`, `plus`, `minus` and `wait`. The first button comes after 5 seconds. Each other button comes 0.5 seconds later. `wait` adds 1 second. `tap:X:Y`, `hold:X:Y` and `drag:X1:Y1:X2:Y2` send a touch at the coordinates of the 1280 x 720 window. The touch goes through the hit test and the gestures of Borealis. Each touch takes 1 second. `text:VALUE` gives the text to the next screen that asks for text, for example the search. The keyboard then does not open. `keys:VALUE` pushes keyboard keys: the digits, `.` and `-`, one key each 0.3 seconds. Use it to test the channel number entry, for example `keys:4.1`.

```sh
TWINLEAD_TEST_INPUT="down,down,right,a" ./twinlead -s http://<server>:8089
```

## Test in Ryujinx

Ryujinx can run the app, but it has these limits:

- Its NVDEC emulation cannot decode MPEG-2. Set `"hwdec": "no"` in the configuration to use software decoding.
- Its Bonjour search works only when Ryujinx starts from Finder or with `open`.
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

## The Switch icon

The icon of the Switch menu is `resources/icon.jpg`, a 256x256 JPEG made from `branding/twinlead-icon-1024.png`.

## Builds and releases

GitHub Actions builds the app with `.github/workflows/build.yml`:

- Each push and pull request runs the tests of the client library, builds the Switch NRO, builds the Linux AppImage and builds the macOS app. The NRO, the zip, the AppImage and the macOS disk image are artifacts of the run.
- The macOS job fails when a file of the app links to X11, or needs a macOS version after 26.0.
- On a push, CI signs the macOS app and its disk image with the Developer ID certificate, if the repository has the secrets. On a tag, CI also sends the app and the disk image to Apple for notarization. The release then includes `twinlead-macos-arm64.dmg`. Each notarization attempt stops after 10 minutes, and the script tries 3 times. The macOS job stops after 90 minutes. Without the secrets, the app is signed ad hoc, and the release does not include it.

The repository secrets for the macOS app:

| Secret | Value |
|---|---|
| `MACOS_CERTIFICATE_P12` | The "Developer ID Application" certificate and its private key, exported from Keychain Access as a .p12 file, in base64: `base64 -i certificate.p12 \| pbcopy`. |
| `MACOS_CERTIFICATE_PASSWORD` | The password of the .p12 file. |
| `MACOS_NOTARY_KEY_P8` | The text of the App Store Connect API key file (`AuthKey_<key ID>.p8`). |
| `MACOS_NOTARY_KEY_ID` | The key ID of the API key. |
| `MACOS_NOTARY_ISSUER_ID` | The issuer ID of the App Store Connect API keys. |
- A tag `v<version>` also makes a GitHub release with `twinlead.nro`, `twinlead.zip` and `twinlead-x86_64.AppImage`.
- The Switch build and the Linux build run in containers. CI keeps the containers in the GitHub container registry. A run downloads the container and does not install packages. CI makes a new container only when its Dockerfile changes.

To make a release:

1. Set `VERSION_MAJOR`, `VERSION_MINOR` and `VERSION_ALTER` in `CMakeLists.txt`.
2. Commit the change and push it.
3. Push a tag with the same version, for example `git tag v0.1.0 && git push origin v0.1.0`.

The release job stops when the tag and `CMakeLists.txt` have different versions.

To make a pre-release for testers, add a suffix to the tag, for example `v0.3.0-beta.1`. The version in `CMakeLists.txt` is the version without the suffix. The release job marks the release as a pre-release, so the latest release does not change.

