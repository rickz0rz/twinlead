# Jellyfin backend

Status: done in version 1.0. All steps below are implemented. The text of steps 3 and 4 tells the state at the time of each test.

This document describes how twinlead uses the Live TV API of a Jellyfin server. [server-backends.md](server-backends.md) describes the backend interface. The results come from a test with Jellyfin 12.4.0 on 2026-12-13. The server had two HDHomeRun devices and an XMLTV guide.

## Identification

Each request has an `Authorization` header:

```
Authorization: MediaBrowser Client="twinlead", Device="Nintendo Switch", DeviceId="<id>", Version="0.3.0", Token="<token>"
```

The `Token` part is only in requests after the sign-in. `DeviceId` is a random value that the app makes one time and keeps in the config file as `jellyfin_device_id`. The server shows the device in its list of devices. To remove the access, remove the device in the dashboard of the server.

The token goes only in the header. It is never in a URL, because the app writes URLs to the log.

## Find a server

- **Discovery:** the app sends the UDP text `Who is JellyfinServer?` to port 7359, as a broadcast and to the local host. A server answers with JSON: `Address`, `Id` and `Name`.
- **Address:** the person can type the address. The default port is 8096.
- **Check:** `GET /System/Info/Public` needs no token. `ProductName` must be `Jellyfin Server`.

## Sign in

The preferred method is Quick Connect, because the Switch has a bad text input.

1. `GET /QuickConnect/Enabled`. When it is `false`, the app asks for a user name and a password.
2. `POST /QuickConnect/Initiate` gives `Code` (6 digits) and `Secret`. The app shows the code.
3. The person opens a signed-in Jellyfin app, opens Quick Connect and enters the code.
4. The app sends `GET /QuickConnect/Connect?secret=<secret>` each 3 seconds. `Authenticated` becomes `true`.
5. `POST /Users/AuthenticateWithQuickConnect` with `{"Secret": "<secret>"}` gives `AccessToken` and `User.Id`.

The other method is `POST /Users/AuthenticateByName` with `{"Username": ..., "Pw": ...}`. The app does not keep the password.

The config file keeps `server_token` and `server_user` (the user identifier).

## Guide

- **Channels:** `GET /LiveTv/Channels?UserId=<user>&Fields=...`. `Id` is the channel identifier, and `ChannelNumber` is the number. `ImageTags.Primary` gives the logo: `/Items/<id>/Images/Primary?tag=<tag>`. Images need no token. `IsHD` was empty on all 485 tuner channels and all 1,606 programs of the test server. Thus the Jellyfin channels are not HD channels.
- **Programs:** `POST /LiveTv/Programs` with `UserId`, `MinEndDate`, `MaxStartDate` and `Fields: ["Overview", "Genres"]`. Without `ChannelIds`, the response has all channels. 3 hours for 555 channels was 1678 programs, 1.3 MB of JSON, in 0.13 seconds.
- **Times:** `StartDate` and `EndDate` are UTC, for example `2026-12-14T08:00:00.0000000Z`.
- **Categories:** `IsMovie` gives the category "Movie". `IsSports` gives "Sports event". `IsNews` gives the genre "News", and `IsKids` gives "Children". Thus the guide filters work as with Channels DVR.
- **Images:** the program image is `/Items/<program>/Images/Primary?tag=<tag>`. On the test server, 1671 of 1678 programs had the same tag, and the server answered 500 for it. The app then shows no image.
- **Seasons:** some XMLTV data has the year as the season, for example season 2026, episode 1213. The client ignores a season of 1900 or more, and its episode number.

## Live TV

1. `POST /Items/<channel>/PlaybackInfo` with `AutoOpenLiveStream: true` and a device profile. The profile allows direct play of MPEG-TS with MPEG-2, H.264 and HEVC video and AC-3, E-AC-3, AAC, MP2 and MP3 audio. The server opens the tuner. The response has `PlaySessionId` and a media source with `Id` and `LiveStreamId`. In the test, this request took 4.2 seconds.
2. The stream is `GET /Videos/<channel>/stream?static=true&container=ts&mediaSourceId=...&liveStreamId=...&playSessionId=...`. It is the MPEG-TS of the tuner, as with Channels DVR. The first byte came after 0.05 seconds. The player needs no extra buffer.
3. `POST /Sessions/Playing` when the playback starts, and `POST /Sessions/Playing/Progress` each 10 seconds. The server then shows the session in its dashboard.
4. `POST /Sessions/Playing/Stopped`, then `POST /LiveStreams/Close?liveStreamId=...`. The tuner became free within 2 seconds in the test.

## Steps

1. **Core library:** `jellyfin::Client`, `jellyfin::Backend` and discovery, with tests. Done.
2. **App:** the item "Jellyfin" on "Choose a Server", the server list, the Quick Connect screen, the password sign-in, the guide and live TV. Done. The password sign-in is not tested in the app yet.
3. **Recordings and timers:** done. The list, playback and the watch state came first. The timers, the series timers, the skip and the delete came later.
   - `GET /LiveTv/Recordings` gives the recordings of the user. The episodes of a series are in one entry, with the `SeriesId`. A movie or a program without a series has an entry of its own.
   - While a recording continues, it has the type `Recording`, `Status` is `InProgress`, and it has no `RunTimeTicks`. The app uses `StartDate` and `EndDate` for its length. After the recording, the server reads the file again: the type becomes `Episode`, and `Name` becomes the file name, for example "Show S2026E1214". The app does not show such a name as the episode title.
   - The player opens `/Videos/<id>/stream?static=true` with the token in the `Authorization` header.
   - The player saves the position with `POST /UserItems/<id>/UserData` (`PlaybackPositionTicks`). `POST /UserPlayedItems/<id>` marks an item as played and removes the position. `DELETE` on the same path marks it as not played.
   - The images of a recording need no token.
   - Test on 2026-12-14 with Jellyfin 12.4.0 and the macOS build: a timer recorded 56 seconds of a channel. The app showed it, played it (first frame after 397 ms), marked it as watched near the end, and marked it as not watched from the Options menu. A timer on a channel that the tuner cannot receive failed with "Unable to find host to play channel", and the server tried again each minute until the timer was deleted.
   - Not done: the timers (the recording buttons and the upcoming recordings), and the delete of a recording.
4. **Favorites:** `UserData.IsFavorite` of a channel, and `POST /Users/<user>/FavoriteItems/<id>`. Done.
