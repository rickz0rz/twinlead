# Plex backend

Status: done in version 1.0. Steps 1 and 2 are below. After step 2, the app got the recordings, the recording buttons, the delete, the favorites of the account, the transcoded stream, the commercial skip and the live updates. The client is in `core/include/twinlead/plex/client.hpp`. The app uses it through `twinlead::plex::Backend` (`core/include/twinlead/plex/backend.hpp`).

This document describes how twinlead can show the live TV guide of a Plex Media Server and play its channels. It records the requests and the results of tests on two Plex servers with HDHomeRun tuners. Refer to [server-backends.md](server-backends.md) for the general backend design.

## Sources

- The official API reference: https://developer.plex.tv/pms/ (version 1.2.5). The page contains the full OpenAPI 3.1 file in its `__redoc_state` script.
- Tests on Plex Media Server 1.43.6 with Plex Pass, two HDHomeRun devices and the Plex cloud guide.

The developer site says that Plex does not review, approve or endorse community tools. twinlead must show the same type of notice for Plex as for Fancy Bits.

## Sign-in

twinlead uses the PIN sign-in of plex.tv:

1. `POST https://plex.tv/api/v2/pins` gives an `id` and a four-character `code`.
2. The app shows the code and the address `https://plex.tv/link`. The user enters the code there.
3. The app sends `GET https://plex.tv/api/v2/pins/<id>` one time each second. `authToken` is null until the user enters the code.
4. `GET https://plex.tv/api/v2/resources?includeHttps=1&includeRelay=1` gives the servers of the user. Each server has an `accessToken` and a list of connections. The client tries local connections first and the relay last.

All requests send these headers:

| Header | Value |
|---|---|
| `Accept` | `application/json`. Without it, Plex sends XML. |
| `X-Plex-Client-Identifier` | A random UUID. The app makes it one time and keeps it. |
| `X-Plex-Product` | `twinlead` |
| `X-Plex-Version`, `X-Plex-Platform`, `X-Plex-Device-Name` | The app version, the platform and a device name. The account shows the device name in its list of authorized devices. |
| `X-Plex-Token` | The token, after the sign-in. |

`GET https://plex.tv/api/v2/user` checks a saved token. Status 401 means that the token is not valid. Another error status does not mean that the token is bad.

The token gives access to the Plex account. The app must not write it to the log. The config file keeps it, as it keeps the other settings.

Plex also has a newer sign-in with Ed25519 keys and tokens that expire after 7 days. The documentation recommends it for new apps. The PIN sign-in is simpler, and its tokens do not expire. mbedTLS on the Switch has no Ed25519, so the newer sign-in needs one more library. This is an open question.

## Live TV data

| Data | Request |
|---|---|
| Server name | `GET /` (`friendlyName`) |
| DVRs | `GET /livetv/dvrs` |
| Channels | `GET /<epgIdentifier>/lineups/dvr/channels` |
| Guide | `GET /<epgIdentifier>/grid?type=1,4&sort=beginsAt&endsAt>=<start>&beginsAt<=<end>` |

A DVR has a guide lineup, a guide provider (`epgIdentifier`, for example `tv.plex.providers.epg.cloud:3`) and one or more tuner devices. Each device has a channel mapping from the guide channel key to the channel of the tuner, for example `2.1`. A channel that no device has in an enabled mapping is hidden.

An HD channel has `"isHd": true`. The other channels do not have the field. On the two test servers, 108 of 364 channels and 106 of 352 channels had it. The flag sets `hd` of the channel, thus the HD badge and the HD and SD guide filters work.

The guide request gives all channels for a time window. Type 1 is a movie and type 4 is an episode. Each guide item has one `Media` entry for each channel that shows it. The client makes one airing for each entry.

Results for a lineup of 364 channels and a window of 3 hours:

- 1,459 to 1,508 airings.
- 3.6 MB of JSON, or 400 KB with gzip.
- 0.5 seconds on the local network.

The guide items have titles, summaries, times, genres, content ratings, Gracenote images and a `premiere` flag. The client changes them to the `Airing` type of the library:

| Airing field | Plex field |
|---|---|
| `title`, `episode_title` | `grandparentTitle` and `title` for an episode, `title` for a movie. An episode title that repeats the show title becomes empty. |
| `time`, `duration` | `Media.beginsAt` and `Media.endsAt` |
| `series_id`, `program_id`, `movie_id` | `grandparentGuid`, `guid` |
| `image` | The first `Image` of type `snapshot`, `background` or `coverPoster` |
| `genres` | `Genre.tag`. The names are Gracenote names, for example `Sports event` and `News`. |
| `categories` | `Movie`, `Series`, and `Sports event` or `Sports non-event` from the genres |
| `tags` | `New` when `Media.premiere` is `1` |

The one-day request of the documentation (`grid?channelGridKey=<key>&date=<date>`) gave no items in the tests.

## Live playback

These steps play a live channel:

1. **Tune.** `POST /livetv/dvrs/<dvr>/channels/<channel key>/tune` with an `X-Plex-Session-Identifier` header. The value is a new UUID for each time the user watches a channel. The server tunes a tuner and starts a live session. The response gives the session ID (`Media.uuid`), the key of the grab operation, the metadata key and the rating key. When the server cannot tune, the response has status 200, `"status": -1` and a message.
2. **Stream.** The player opens `GET /video/:/transcode/universal/start.m3u8` with `path=/livetv/sessions/<session ID>`, `session=<the same UUID>` and the client parameters in the query. The response is an HLS playlist.
3. **Timeline.** While the player plays, the app sends `POST /:/timeline?ratingKey=…&key=…&state=playing&time=…` each 10 seconds, with the same session header. The server dashboard then shows twinlead as the player.
4. **Stop.** `GET /video/:/transcode/universal/stop?session=<UUID>`, then `DELETE` on the path of the grab operation. The server frees the tuner in less than 5 seconds.

Important details from the tests:

- The session header of step 1 and the `session` value of step 2 must be the same. If they are different, the server logs "Failed to find consumer" and sends 404.
- The playlist path in the tune response (`/livetv/sessions/<id>/<consumer>/index.m3u8`) is for the server only. A client gets 404.
- The stream request needs a client profile. The server finds the base profile from `X-Plex-Client-Profile-Name` or from `X-Plex-Platform`. It has no profile for most platforms, for example `macOS`, and then it sends 400. The client sends `X-Plex-Client-Profile-Name=Generic`.
- The client also sends `X-Plex-Client-Profile-Extra` with an HLS target for H.264, HEVC and MPEG-2 video and AAC, AC-3, E-AC-3 and MP3 audio. Then the server copies the broadcast. The test stream was MPEG-2 1280x720 with AC-3 5.1, and the first segment was ready after 2 seconds. Without the addition, the server converts the stream to H.264 and AAC.
- A separate `decision` request before the stream is not necessary.
- When no client reads a session, the server ends it after some minutes.

`plex::Client::live_stream_url()` gives a URL with the token in its query. Do not write this URL to the log. The app uses `plex::Client::live_stream()` instead. It gives the URL without the token and an `X-Plex-Token` header line. mpv sends the header with the `http-header-fields` option, also for the playlists and the segments of the HLS stream. The app log shows the URL, but not the token.

The server makes segments of 1 second while the tuner sends the channel. A player at the live edge waits for each segment, and the audio stops for short times. `StreamRequest::buffer_seconds` is 3 for a Plex stream. The app then sets the mpv options `cache-pause-initial` and `cache-pause-wait` for that stream only. In a test of 2026-12-13, playback without the buffer had 4 audio underruns in 45 seconds. With the buffer, it had none in 60 seconds. The first frame comes at the same time, but the playback starts 3 seconds later.

## Server problems

- A Plex Media Server on macOS needs the Local Network permission to read the tuners. Without it, the tune request fails with "Could not tune channel. Please check your tuner or antenna." The server log shows "No route to host" for the tuner address.

## Steps

1. **Library client.** Done:
   - `plex::Account` for the sign-in and the server list.
   - `plex::Client` for the DVRs, the channels, the guide, tune, the stream URL, the timeline and stop.
   - Tests with made-up data, and a `--plex` option in `twinlead_probe`.
2. **App connection.** Done:
   - The "Choose a Server" screen has the item "Plex Media Server". It opens the sign-in screen. The sign-in screen shows the PIN code and checks it each 2 seconds. When the code expires, the screen gets a new code.
   - After the sign-in, the screen lists the servers of the account. The app tries the addresses of the selected server in this order: local, then remote, then the relay. A local `plex.direct` address is followed by the plain `http` address, because some routers do not resolve `plex.direct` names to local addresses. The app uses the first address that answers `GET /livetv/dvrs`.
   - The guide shows each channel of the lineups of all DVRs of the server. The backend keeps the DVRs and their channels for 30 minutes.
   - The player tunes the channel on a background thread, then plays the stream. It sends the timeline each 10 seconds. When the player changes the channel or closes, it sends the timeline with `state=stopped`, then stops the session.
   - At step 2, the recordings, the recording buttons and the favorites were not shown for a Plex server. Later releases added them.
   - Test on 2026-12-13 with the macOS build and the remote address of the test server: the guide had 352 channels after 1.6 seconds. The first frame came 2 seconds after the tune. A channel change freed the first tuner in less than 1 second. After the player closed, all tuners were free.
3. **Recordings.** The list, playback and the watch state are done:
   - Plex has no list of recordings. A recording is a usual library item. The DVR puts it in the TV show or movie library that the user selected. Its media has `"origin": "dvr"`, and `mediaGrabStatus` is `inprogress` while the recording continues.
   - The server cannot filter for `origin`. Thus the client reads all the episodes (`type=4`) of each show library and all the movies (`type=1`) of each movie library, in pages of 200 items, and keeps the items from the DVR.
   - The episodes of a show are in one entry, with the rating key of the show as its id. The movies of a library are in one entry with the name of the library.
   - The player opens the file of the media part (`/library/parts/...`) with the token in a header line.
   - The player saves the position with `/:/progress` and marks an item as watched with `/:/scrobble`. "Mark Unwatched" sends `/:/unscrobble`.
   - The server ignores a position near the start. In a test on 2026-12-14, it kept a position of 120 seconds and ignored a position of 30 seconds. `/:/unscrobble` removed the position and the watch state.
   - Test on 2026-12-14 with the macOS build and the remote address of the test server: the first frame of a recording came 310 ms after the load.
   - The images come from the photo transcoder of the server in the size of the view. The image cache sends the token in a header line to the server of the configuration only. The URLs and the disk cache do not contain the token.
   - Not done: the upcoming recordings, the recording buttons (`/media/subscriptions`), the delete of a recording and the commercial markers.
   - The recording buttons must use the words of the Plex apps. "Pass" and "Series Pass" are words of Channels DVR. A text key can have a variant for one server type, for example `add_pass@plex`. The app uses the variant for that server type, and the usual key for the other server types.
4. **Captions.** Make sure that the copied stream keeps the ATSC captions (A/53) for the caption option of the player.

## Open questions

- **Sign-in:** keep the PIN sign-in, or move to the Ed25519 sign-in?
- **Shared servers:** do the requests work with the token of a friend's server, and does Live TV need Plex Pass on that server?
- **Captions:** are the captions in the copied stream? The test segment of 2 seconds was too short to show them.
- **Recordings:** the format of the subscription requests. Can the app delete a recording only when the server allows the delete of media?
