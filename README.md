<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="branding/twinlead-logo-color-on-dark.svg">
    <img src="branding/twinlead-logo-color-on-light.svg" alt="twinlead" width="320">
  </picture>
</p>

# twinlead

twinlead is a TV guide and player for live TV and recordings. It works with Channels DVR, Plex Media Server and Jellyfin. It runs on the Nintendo Switch, the Steam Deck, Linux and macOS. With Plex and Jellyfin, it shows only live TV and DVR recordings, not the other media of the server. The name comes from twin-lead, the flat two-wire cable that connected the antenna to the TV.

twinlead is not made or supported by Fancy Bits, LLC (Channels DVR), Plex, Inc. or the Jellyfin project. Report problems in the [issues of this project](https://github.com/rickz0rz/twinlead/issues), not to them. Channels and Channels DVR are trademarks of Fancy Bits, LLC. Plex is a trademark of Plex, Inc.

<p align="center">
  <img src="docs/screenshots/guide-dark.png" alt="The guide in the Dark theme" width="32%">
  <img src="docs/screenshots/guide-mc7.png" alt="The guide in the MC7 theme" width="32%">
  <img src="docs/screenshots/guide-mcxp.png" alt="The guide in the MCXP theme" width="32%">
</p>

## Features

- The guide of the server, with filters for HD channels, favorites, categories and channel collections.
- On a computer, a larger window shows a longer time range in the guide: 90 minutes at 1280 points wide, and 30 minutes more for each additional third.
- The guide opens on the channel that you watched last. After the player closes, the guide shows the channel that played last.
- On Now: a tile for each channel, with the program on now.
- Live TV, with captions. Up and down in the player change the channel.
- Pause live TV, go back in it, and return to live.
- Program details, with buttons to record an airing or make a series pass.
- Recordings, with the saved watch position and commercial skip.
- Favorite channels: add and remove them in the app. The other apps of the server use the same favorites.
- Search of the guide and the recordings.
- Saved servers: change to a server that you used before, with no new sign-in.
- A transcoded stream from the server, for a channel that does not play in its original format.
- Live updates: when a recording is scheduled, cancelled, added or deleted on the server or in another app, the guide and the library show the change.
- When the app cannot reach the server for 3 seconds, a strip under the header says so. The app tries again. When the server answers, the strip goes away and the screens load again.
- Built-in themes, and themes that you make.

Most features work with all three servers. With a Plex or Jellyfin server, the app can record one airing or a series, cancel them, and delete a recording when the server allows it. The favorites, the transcoded stream, the commercial skip, the live updates and the search also work with Plex and Jellyfin. [Select the server](#select-the-server) tells the differences.

<p align="center">
  <img src="docs/screenshots/details.png" alt="The details of a program, with the recording buttons" width="49%">
  <img src="docs/screenshots/player.png" alt="The player with the time bar and the program information" width="49%">
</p>

<p align="center">
  <img src="docs/screenshots/library.png" alt="The Library in the MC7 theme, with the episodes of a show" width="49%">
  <img src="docs/screenshots/search.png" alt="The search results in the MCXP theme" width="49%">
</p>

## Platforms

| Platform | Status |
|---|---|
| Nintendo Switch | Released, as homebrew |
| Steam Deck and Linux (x86_64) | Released, as an AppImage |
| macOS (Apple silicon) | Released, as a signed and notarized app for macOS 26.0 and later |
| Apple TV (tvOS) | Planned |

## Install on the Switch

1. Download `twinlead.zip` from the latest release on the [releases page](https://github.com/rickz0rz/twinlead/releases).
2. Extract the zip at the root of the SD card. The NRO goes to `/switch/twinlead/twinlead.nro`.
3. Start the app from the homebrew menu.

Before version 0.3.0, the app had the name "channels-switch". If you have the old version, delete the `/switch/channels-switch` folder. At its first start, twinlead moves the settings from `/config/channels-switch/config.json` to `/config/twinlead/config.json`.

Start the homebrew menu from a game (hold R while the game starts), not from the album. In applet mode, the app has less memory and fewer network connections.

## Install on the Steam Deck

1. In Desktop Mode, download `twinlead-x86_64.AppImage` from the latest release.
2. Open the properties of the file and make it executable, or run `chmod +x twinlead-x86_64.AppImage`.
3. In Steam, select "Add a Non-Steam Game" and select the AppImage. Then the app is also in Game Mode.

The same AppImage also runs on other Linux computers.

## Install on a Mac

The app needs a Mac with Apple silicon and macOS 26.0 or later.

1. Download `twinlead-macos-arm64.dmg` from the latest release on the [releases page](https://github.com/rickz0rz/twinlead/releases).
2. Open the disk image and drag `twinlead` to the Applications folder.
3. Start the app from the Applications folder.
4. When macOS asks for the Local Network permission, allow it. The app needs it to find and use a server on your network.

The app and the disk image are signed, and Apple notarized them. You do not have to change the security settings of macOS.

To update the app, close it. Then do steps 1 and 2 again and replace the old app. The app keeps your settings.

## Select the server

At the first start, the app shows the "Choose a Server" screen. Select the type of server.

For a Channels DVR server, select "Channels DVR Server". The screen lists the Channels DVR servers that the app finds on the local network with Bonjour. Select a server, or select "Enter Address" and type the address of the server, for example `192.0.2.10` or `dvr.local:9000`. The app adds `http://` and the port 8089 when they are not in the address.

For a Jellyfin server with Live TV, select "Jellyfin". The screen lists the Jellyfin servers that the app finds on the local network. Select a server, or select "Enter Address" and type its address. The app adds `http://` and the port 8096 when they are not in the address. Then the app shows a Quick Connect code. On a device that is signed in to Jellyfin, open your profile, select "Quick Connect" and enter the code. If Quick Connect is off on the server, select "Sign In with Password". The password shows on the screen while you type it. With a Jellyfin server, the app has the guide, live TV, the recordings and the upcoming recordings. It can record one airing or a series, and cancel them. It can also skip one airing of a series. It can delete a recording when the Jellyfin user can delete content. Each Jellyfin user has different favorite channels.

The app gets the Jellyfin recordings from the Live TV recordings list of the server. A recording folder in a library with the content type "Shows" works. If the Library of the app has no recordings, open the Libraries page of the Jellyfin dashboard and examine the library of the recording folder. A library with "Mixed content" does not show its recordings in the list. You cannot change the content type of a library. Remove the library, then add it again with the same folder and the content type "Shows". The recordings stay on the disk.

For a Plex Media Server with Live TV, select "Plex Media Server". The app shows a code. On a phone or a computer, go to https://plex.tv/link and enter the code. Then select the server. With a Plex server, the app has the guide, live TV, the recordings and the upcoming recordings. It can record one airing or all episodes of a show, and cancel them. Plex cannot skip one airing of a show. The app can delete a recording when the server setting "Allow media deletion" is on. It is off by default. The favorite channels are the favorites of the Plex account. plex.tv keeps them.

The app saves the server only when the server answers. To change the server later, go to the settings and select "Change Server".

"Choose a Server" also lists the saved servers, the last used first. The app saves each server that you use, with its sign-in. Select a saved server to use it again with no new sign-in. To remove a saved server and its sign-in, press X on it. The app asks first. The current server stays in use until you select another server.

On macOS, the search needs the Local Network permission. macOS asks for it the first time the app searches. If the app starts from a terminal, macOS asks for the permission of the terminal app.

## Controls

On a computer, use these keys for the buttons of the Switch. A game controller also works.

| Button | Key |
|---|---|
| A | Enter |
| B | Escape |
| + | = or Shift and = (or + on the keypad) |
| − | - (or - on the keypad) |
| X, Y, L, R | X, Y, L, R |
| ZL, ZR | Q, E |
| Right stick press | F |
| D-pad | Arrow keys |

The keys for +, −, X, Y, L and R do not operate in the text dialog, for example when you enter a server address.

The hints at the bottom of the screen show the keys after you push a key. They show the buttons after you push a button on a controller. At the start, they show the buttons only if a controller is connected.

In the guide:

| Button | Function |
|---|---|
| D-pad | Move in the guide. Left from the first program goes to the channel. |
| A | On a channel: show the channel screen. On a program: show its details. |
| X | Watch the channel of the focused row. |
| ZL, ZR | Go up or down one page. |
| Y | Open the Filter menu. Its first items move the time line: "Now" goes back to the current time, and "+24 Hours" goes one day later on the same channel. When the time line is on another day, the date shows above the channels. |
| L | Open On Now. |
| −, R | Open the library. Press R again to open the search, and again to open the settings. While live TV plays in the corner of the guide, − stops it. |
| + | Open the settings. |
| Right stick | While live TV plays in the corner of the guide: watch it at full size. |
| B | In the MC7 and MCXP themes: go to the tabs at the top. Up from the first row also goes there. Left and right select a tab, A opens it, and down goes back to the guide. In the other themes: open a menu with On Now, Library, Search, Settings and Exit. |
| B on the tabs | Exit the app. The app asks first. |

If you select "+24 Hours" again while the guide loads, the guide goes to the last day you selected. If the guide cannot load that day, press Right to try again.

On a computer, type a channel number to go to it, in the guide or while live TV plays. Use the number keys or the keypad, and "." for the dot. After the first digit, "-" also gives the dot. A box at the top right shows the number. The app goes to the channel 1.5 seconds after the last key, or at once when you push Enter. Escape clears the number.

- The guide moves the focus to the channel, at the same time.
- The player plays the channel. A channel that the guide filter hides plays after the current channel, so that down goes back.
- A number without a dot goes to the lowest subchannel of that number: "4" goes to 4.1. A channel with the number 4 comes first.
- If no channel has the number, the app shows "No channel" and the number. If the guide filter hides the channel, the app says so, and the filter does not change.

In the MC7 and MCXP themes, live TV continues when you go back from the player to the guide. The video shows in the lower-left corner of the guide, and the sound stays on. The tuner stays in use.

- To watch the channel at full size again, push the right stick (F on a computer), push X on the channel, or tap the video. A label on the video shows the button. A pause and the place behind live stay.
- To watch another channel, push X on that channel.
- To stop, push −.
- On the other screens, the sound continues without the video. When you play a recording, the live TV stops.

In the other themes, live TV stops when you go back to the guide. Recordings stop in all themes.

A red dot in the guide shows a program that the server records. A red ring shows an airing that a pass skips.

The Filter menu (Y) selects the channels that the guide shows. The name of the filter is above the channel column. The app keeps the filter when it closes.

| Filter | Channels |
|---|---|
| All Channels | All channels that are not hidden. |
| HD Channels, SD Channels | The channels that the server marks as HD, or the other channels. |
| Favorite Channels | The favorite channels of the server, or of the Plex account. To add or remove a favorite, use the channel screen. The other apps of the server use the same favorites. |
| Movies, Sports, News, Kids, Drama | The channels that show a program of the category now. The rules are the same as in the guide of the web UI of the server. Drama also uses the genres of the program. The app selects the channels when the filter changes, when it gets the guide, and when the programs on now change. The focus stays on its channel. |
| A channel collection | The channels of the collection, in the order of the collection. The menu shows the channel collections of the server after the other filters. |

In the settings file, `guide_filter` is `all`, `hd`, `sd`, `favorites`, `movies`, `sports`, `news`, `kids`, `drama`, or `collection:<slug>` for a channel collection.

The channel screen shows the logo and the names of the channel:

| Button | Function |
|---|---|
| Watch Channel | Watch the channel. |
| Add to Favorites, Remove from Favorites | Change the favorite value of the channel on the server. For a Plex server, plex.tv keeps the value. |
| Collections | Add the channel to a channel collection of the server, or remove it. The button shows only when the server has channel collections. |

In the details of a program:

| Button | Function |
|---|---|
| Watch Live, Watch Channel | Watch the channel of the program. The label is "Watch Live" when the program is on now. |
| Record | Schedule a recording of this airing. The recording gets the default padding of the server. |
| Cancel Recording | Delete the scheduled recording. When the recording has started, the button is "Stop Recording", and the app asks first. |
| Skip Recording | For an airing that a pass records: do not record this airing. The pass continues. "Record" undoes the skip. Jellyfin calls this button "Do Not Record". Plex does not have it. |
| Create Pass | Make a series pass: record new episodes, or record all episodes. Plex calls this button "All Episodes", with "New Airings Only" or "New and Repeat Airings". Jellyfin calls it "Record Series". |
| Remove Pass | Delete the series pass. The server also cancels the scheduled recordings of the pass. The app asks first. Plex calls this button "Cancel All Episodes", and Jellyfin calls it "Cancel Series". |

On Now shows a tile for each channel of the guide filter, in the order of the guide. Each tile shows the program on now, its times and a progress bar.

| Button | Function |
|---|---|
| D-pad | Move between the tiles. |
| A | Watch the channel. Up and down in the player change to the other channels of the filter. |
| + | Show the details of the program. On a channel with no program on now, show the channel screen. |
| ZL, ZR | Go up or down one page. |
| Y | Open the Filter menu. The guide uses the same filter. |
| B, R | Go back to the guide. |

In the library:

"Continue Watching" is the first entry when some recordings are not finished. It lists them from all shows, the newest recording first. Each recording shows its progress and the minutes left. Press A to continue a recording, or X to start it again. A recording leaves the list when you watch it to the end, mark it as watched, or delete it.

The next entry is "Upcoming" when the server has scheduled recordings. It lists them, the earliest first. Press A on a recording to see its details. There you can cancel a recording of one airing. With a Channels DVR or Jellyfin server, you can also skip an airing of a series.

| Button | Function |
|---|---|
| D-pad | Move in the list. Right goes from a show to its episodes. |
| A | On a show: go to its episodes. On an episode: play it from the saved position. |
| X | Play the episode from the start. This button is available only on an episode with a saved position. |
| ZL, ZR | Go up or down one page. |
| Y | Get the recordings again. |
| + | Open the Options menu. On an episode: mark it as watched or unwatched, or delete it. On a show: delete its watched episodes. |
| B, L | Go back to the guide. |
| R | Open the search. |

In the search:

Press A on the text box and type the text. The search starts when the keyboard closes. Each list shows when the server answers for it. The focus goes to the first result that comes, and a list that comes later does not move it. "Library" shows the recorded shows that match by name, and the shows of the episodes that match by title or summary, with 40 episodes at most. "Upcoming" shows the airings of the guide that match, the soonest first, on the channels of the guide. A red dot marks an airing that the server will record.

You can open a result while the guide search or the check for scheduled recordings continues. Wait for the check to finish before you use the red dots to see which programs will record.

| Button | Function |
|---|---|
| A | On the text box: type the text. On a show: open it in the library. On an airing: show the details of the program. |
| L | Go back to the library. |
| R | Open the settings. |
| B | Go back to the guide. |

In the settings:

The settings are on the left. The About text is on the right: the version, the notices, the project page, and the type, name and address of the server. Below the server, the About text shows the default recording padding of the server and the free space of its recordings disk. Plex gives no free space. A Jellyfin server gives the free space only to an administrator. To change the padding, use the web UI of the server.

A new recording or series pass on a Channels DVR server gets the default padding of the server, as in the web UI of the server. The Library shows "Won't record" for a scheduled recording that the server cannot make, and "Conflict: no tuner may be free" when Plex or Jellyfin reports a conflict.

| Setting | Function |
|---|---|
| Change Server | Select another server. |
| Theme | Select the theme. |
| Always Show Channel Logos | Only in a theme that shows channel names (MC7 and MCXP): show the logo of the channel in place of its name. A channel without a logo shows its name. |
| Stream Format | "Original" plays the stream as the tuner sends it. "Transcoded" plays an HLS stream that the server converts to H.264 and AAC. Try "Transcoded" when a channel does not play. The setting applies to live TV and recordings. Plex and Jellyfin convert to 1080p at 8 Mbit/s at most. A recording that the server converts can start more slowly. |
| Skip Commercials Automatically | The start value of the commercial skip of the player. The Options menu of the player changes it for the current recording only. Plex needs "Detect commercials" on in the DVR settings. Jellyfin needs a media segment plugin that finds commercials. |
| Refresh Guide | Get the guide again from the server, then go back to the guide. |
| Channel Numbers | Only with a Plex server: show the channel numbers as "2" or "002". |
| Clear Image Cache | Delete the saved images. |

L goes back to the search. B and + go back to the guide.

In the player:

| Button | Function |
|---|---|
| A | Pause or continue. |
| B | Close the player. |
| + | Show the time bar and the program information. Press + again to open the options: captions, caption style, audio track, technical info and the commercial skip. The menu stays open after a change and shows the new value. Caption Style and Audio open a list of their values. Press B to close the menu. |
| X | Skip the commercial break, while the prompt shows. When live TV is behind, go to live. |
| Up, down | Go to the next or the previous channel. For a recording, show the time bar. |
| R | Go back to the last channel. Press R again to return. A channel that did not show video does not count. A server change clears the history. |
| Y | Open the mini-guide over the video. See below. |
| Left, right | Go back 10 seconds or forward 30 seconds. Live TV stops at live. |

For live TV on a saved server, open the player options and select "Next tune of this channel". Press A to select "Transcoded", "Original" or "Use Settings". The change applies the next time you open this channel. It does not stop the video or change the format for recordings. Select "Use Settings" to use the Stream Format setting again.

Turn on Technical Info to see the current stream format, the number of playback retries and the estimated time to start the video.

The mini-guide shows five channels with the program on now and the next program. The bar on the left marks the channel that plays. Up and down move the selection, and A watches the selected channel. B or Y closes the mini-guide. The video continues behind it, and the pause and the place behind live do not change. The mini-guide closes after 15 seconds without a button. It shows only for live TV with more than one channel.

### Touch

The touch screen of the Switch works in all screens. On a computer, the mouse does the same: the left button is a finger, and the right button is a long press.

| Touch | Function |
|---|---|
| Tap | Select: a tab, a button, a list item, a setting. In the guide: open a program or a channel, as A does. A tap on the filter name opens the Filter menu. In On Now: watch the channel. In the library: focus a show, or play an episode. |
| Tap a button hint | Do what its button does, for example B Back, Y Filter, + Options. The A hint and the arrow hints do not take taps, because you tap the item. In the player, the hints are in a row below the program information. There, the A hint (Play / Pause) and the R hint (Last) also take taps. |
| Press and hold (right-click) | In the library: the Options menu of the episode or the show. In On Now: the details of the program. |
| Swipe in the guide | Up and down scroll the channels. Left and right move the time 30 minutes for each half hour of swipe, when you let go. |
| Swipe in On Now or the library | Up and down scroll the tiles or the column. |
| Player | Tap the picture: show or hide the information. Swipe right or left to go forward 30 seconds or back 10 seconds, or tap the time bar to go to that time. Tap "Go to Live" to return to live TV. In the mini-guide, tap a channel to select it, and tap it again to watch it. A tap outside the mini-guide closes it. |

When live TV is paused or moved back, the time below the progress bar shows how far it is behind live. Press X to go to live. The app keeps the last part of the channel in memory, from the time when you opened the channel. The length depends on the channel. For broadcast HD, it is approximately 10 minutes on a computer and 5 minutes on a Switch. In applet mode on a Switch, it is less than one minute. A change of channel clears it. If a pause is longer than the app or the server can keep, the app opens the channel again at live.

The progress bar of a recording shows the commercial breaks in yellow. The player skips a break when playback goes into it. To watch a break, seek into it, or set "Commercial Skip" to Off in the options. With "Commercial Skip" off, a prompt shows for 10 seconds when a break starts. Press X to skip the break.

The caption style is "Outline" (white text with a black outline, the default) or "Background" (white text on a black box for each line, as on a TV). The app keeps the style in `caption_style` (`outline` or `background`).

The app keeps the caption state. When you turn on the captions, they are on for the next channels and recordings, also after a restart. The app also keeps the language of the audio track that you select. The next channels and recordings play a track in that language when they have one. Else they play their default track. A track without a language clears the choice.

The captions use the Noto Sans Mono font. The font is in `resources/captions`, and its license (SIL Open Font License 1.1) is in `resources/licenses`.

The player saves the watch position of a recording to the server each 10 seconds, and when it closes. When less than 2 minutes remain, it marks the recording as watched. Thus the other Channels apps continue at the same position. "Mark Unwatched" also sets the position to the start.

Before a delete, the app asks for confirmation. Cancel has the focus. With Channels DVR, a deleted recording goes to the trash of the server, and the web UI of the server can restore it. Plex and Jellyfin delete the file from the disk. You cannot restore it. The menu then says "Delete" in place of "Move to Trash".

## Settings

The app saves the server in a JSON file:

- Switch: `sdmc:/config/twinlead/config.json`
- macOS and Linux: `~/.config/twinlead/config.json`

```json
{
  "server_url": "http://192.0.2.10:8089",
  "server_name": "Living Room",
  "theme": "dark",
  "guide_filter": "hd",
  "caption_style": "outline",
  "log_file": "sdmc:/config/twinlead/twinlead.log"
}
```

For a Plex server, the file also has `server_type` (`plex`), `server_token` and `plex_client_id`. Plex lineups can have channel numbers such as `002`. The guide shows `2`, as Channels DVR does. Set `plex_channel_zeros` to `true` to show `002`. `server_token` gives access to the Plex server. The file is not encrypted, also on the SD card of the Switch. Do not share the file. To remove the access, go to the device list of your Plex account and remove the twinlead device.

`always_show_logos` and `skip_commercials` are `true` or `false`. `stream_format` is empty for the original stream, or `hls` for the transcoded stream. `captions` is `true` or `false`. `audio_language` is a language code such as `spa`, or empty for the default track.

For a Jellyfin server, the file has `server_type` (`jellyfin`), `server_token`, `server_user` and `jellyfin_device_id`. `server_token` gives access to the Jellyfin server. To remove the access, go to the Devices page of the Jellyfin dashboard and remove the twinlead device.

The app writes `server_url`, `server_name`, `server_type`, `server_token`, `server_user`, `server_id`, `servers`, `plex_client_id`, `jellyfin_device_id`, `plex_channel_zeros`, `theme`, `guide_filter`, `caption_style`, `always_show_logos`, `stream_format`, `skip_commercials`, `last_channel`, `captions` and `audio_language`. When it writes them, it keeps the other values. The other values are optional.

`servers` is the list of saved servers, the last used first. Each entry has `name`, `url` and `type`, and can have `user`, `id` (the machine identifier of a Plex server) and `token`. The tokens are in the file without encryption. `server_id` is the machine identifier of the current Plex server.

The theme is `dark` (the default), `light`, `purple`, `mc7`, `mcxp` or `system`. With `system`, the app uses the dark or the light theme of the Switch or of macOS, as the setting is when the app starts. To change the theme in the app, go to the settings and select "Theme". The player always has dark panels, because they show on the video.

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

Colors are `#RRGGBB` or `#RRGGBBAA`. A theme can also set a backdrop with gradients, moving glows and faint text, effects on the guide cells, and the arrangement of the guide. The built-in themes in [`resources/themes`](resources/themes) show all the keys. `mc7.json` and `mcxp.json` use most of the options. [`docs/design/themes.md`](docs/design/themes.md) gives the full format. When a theme file has an error, the theme menu shows "(error)" after its name. Select it to see the error. To see the changes to a theme file, select the theme again in the theme menu.

### Image cache

The app keeps the channel logos and the program images on the disk. Thus the next start does not download them again.

- Switch: `sdmc:/switch/twinlead/cache/images`
- macOS: `~/Library/Caches/twinlead/images`
- Linux: `$XDG_CACHE_HOME/twinlead/images`, or `~/.cache/twinlead/images`

The app keeps each image at the size that it shows. It makes a large image smaller before it keeps it, for example a custom channel logo from another server.

A Gracenote image stays in the cache until the cache is full. A new Gracenote image gets a new URL, so a file in the cache does not become incorrect. An image from another server can change, so the app downloads it again after 7 days. When the download fails, the app shows the old image.

When the files use more than 100 MB, the app deletes the oldest files at start. To delete all the files, go to the settings and select "Clear Image Cache".

## Build from source

### Get the source

```sh
git clone --recurse-submodules https://github.com/rickz0rz/twinlead.git
```

If you cloned without submodules, run this command:

```sh
git submodule update --init --recursive --depth 1
```

### Build for macOS

Install the tools and the libraries that mpv uses:

```sh
brew install meson ninja pkgconf libass uchardet zimg jpeg-turbo little-cms2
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

To make `twinlead.app`, run `packaging/macos/make-app.sh` after `scripts/build-desktop-deps.sh`. The app contains its libraries and no Switch fonts. The script writes the app and a disk image (.dmg) to `build_macos`. The comments at the top of the script tell how to sign and notarize the app. The app supports macOS 26.0 and later. On a newer macOS, Homebrew can give libraries that need that newer macOS. The script then names them, and the app needs the newer macOS too. CI makes the app for each push and keeps the disk image as the `twinlead-macos` artifact. When the repository has the signing secrets, CI signs the app, and a release includes it after Apple notarizes it. Refer to `docs/development.md`.

### Build for the Switch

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

#### Build for the Switch in Docker

You can also build in the container that CI uses. The container has devkitPro and the libraries, so you do not install them.

```sh
docker build -t twinlead-switch packaging/switch
docker run --rm -v "$PWD":/src -w /src -e DEVKITPRO=/opt/devkitpro twinlead-switch scripts/build-switch-ffmpeg.sh
docker run --rm -v "$PWD":/src -w /src twinlead-switch bash -c "cmake -B build_switch -DPLATFORM_SWITCH=ON && cmake --build build_switch -j"
```

CI keeps the Switch and Linux containers in the GitHub container registry. CI makes a new container only when its Dockerfile changes. To get newer devkitPro packages, change the date in `packaging/switch/Dockerfile`.

### Build for Linux and the Steam Deck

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

## Development

[`docs/development.md`](docs/development.md) has the folders of the project, the tests, the test tools and the release steps. The design documents are in [`docs/design`](docs/design).
