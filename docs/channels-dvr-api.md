# Channels DVR HTTP API

Channels DVR does not publish its HTTP API. This document lists the endpoints that we examined on a live server. The server version was 2026.10.24.0621. Other versions can be different.

The server listens on port 8089. The API needs no authentication on the local network.

## Conventions

The server has two families of endpoints:

| Family | Names | Times |
|---|---|---|
| `/status`, `/dvr`, `/api/v1/*` | snake_case | `*_at` values are Unix milliseconds |
| `/devices/*`, `/dvr/*` | PascalCase, with `ID` in uppercase (`ChannelID`, `TeamIDs`) | `Time` is Unix seconds |

Some lists can be `null`, or the key can be missing. The client reads both as an empty list.

The server sends gzip when the request asks for it. The guide for one hour on 556 channels is 2.1 MB as JSON and 0.29 MB with gzip.

An unknown path returns status 404 with the text body `404 not found`.

## Endpoints that the client uses

| Endpoint | Returns | Client method (`channels::Client`) |
|---|---|---|
| `GET /status` | Server name, version, features | `server_status` |
| `GET /dvr` | DVR state, disk use, counts, current activities | `dvr_status` |
| `GET /api/v1/channels` | All channels, with hidden channels | `channels` |
| `GET /devices/ANY/guide?time={unix s}&duration={s}` | Guide: channels with airings | `guide` |
| `GET /devices/ANY/guide/now` | The current airing of each channel | `guide_now` |
| `GET /api/v1/shows` | Recorded shows | `shows` |
| `GET /api/v1/shows/{id}` | One show | `show` |
| `GET /api/v1/shows/{id}/episodes` | Episodes of a show, newest first | `show_episodes` |
| `GET /api/v1/episodes` | All recorded episodes | `episodes` |
| `GET /api/v1/episodes/{id}` | One episode | `episode` |
| `GET /dvr/jobs` | Scheduled recordings | `recording_jobs` |
| `GET /dvr/events/subscribe` | An event stream that stays open | `LiveUpdates` (live_updates.hpp) |

### Guide

The guide endpoint ignores the parameters `channels`, `channel` and `number`. It always returns all channels. Ask for small time windows.

### Events

The event stream sends JSON objects one after the other, with no array and no separator. The first object is `{"Type":"hello","Version":"..."}`. The server then sends the current activities. Seen types: `hello`, `activities.set` and `upnext.updated`.

### Episodes and commercials

`commercials` is a flat list of start and end pairs, in seconds. `Episode::commercial_breaks()` gives the pairs. `playback_time` is the resume position, in seconds.

The episode `id` is also the DVR file identifier for playback.

## Streams

The client makes these URIs. It sends no request.

| Stream | URI |
|---|---|
| Live, MPEG-TS | `/devices/ANY/channels/{number}/stream.mpg` |
| Live, HLS | `/devices/ANY/channels/{number}/hls/master.m3u8` |
| Recording, MPEG-TS | `/dvr/files/{id}/stream.mpg` |
| Recording, HLS | `/dvr/files/{id}/hls/master.m3u8` |

Notes:

- A recording as MPEG-TS supports HTTP range requests (status 206). A player can seek in it.
- The HLS master playlist has a "copy" variant (original video) and H.264 variants from 6 Mbit/s to 0.4 Mbit/s. The audio is AAC.
- When a client reads an HLS playlist, the server shows a "Watching" activity. Read the playlist only to play it.
- A live stream URI tunes a tuner when the player opens it. We did not examine live streams, because they use a tuner.
- Cable and over-the-air channels are often MPEG-2 video and AC-3 audio (`/devices` shows `VideoCodec` and `AudioCodec`).

## Other endpoints that we found

The client does not use these endpoints yet.

| Endpoint | Returns |
|---|---|
| `GET /devices` | Tuners and their channels. It includes the HDHomeRun `DeviceAuth` token. Do not log it. |
| `GET /devices/ANY/channels` | Tuner channels, with codecs and frequencies |
| `GET /dvr/files`, `GET /dvr/files/{id}` | Recording files, with `MediaRegions` (content and ad) and signal statistics |
| `GET /dvr/files/{id}/preview.jpg` | A preview frame of a recording |
| `GET /dvr/groups`, `GET /dvr/groups/{id}` | Show groups, with fan art and TMDB data |
| `GET /dvr/groups/{id}/files` | The files of a group |
| `GET /dvr/rules` | Recording rules (passes) |
| `GET /dvr/collections/channels` | Channel collections: a list of `{slug, name, items}`. `items` has the `ChannelID` values of the guide channels, in the order of the collection. Empty on our server. The format comes from the web UI. |
| `GET /dvr/programs` | Programs that have a recording, by program identifier |
| `GET /dvr/lineups` | Guide lineup of each source |
| `GET /dvr/guide/stations` | Station data for the guide |
| `GET /dvr/guide/search/groups?q={text}` | Guide search: a list of shows, each with `ID`, `Name`, `Image`, `SeriesID` and `Categories`. Many shows have no airings. The format comes from the web UI. |
| `GET /dvr/guide/airings/{ID}` | The airings of one show from the guide search, with `airings`, `group`, `rules`, `series` and `team`. An airing has the fields of a guide airing, with `Channel` and `Channels`. Some shows answer with an error. Skip them. |
| `GET /settings` | Server settings |
| `GET /api/v1/movies`, `GET /api/v1/videos`, `GET /api/v1/collections` | Empty lists on our server, so we do not know the item fields |

## Requests that change the server

The web UI of the server (`/bundle.js`) uses these requests. The app uses all of them except the trash and rule requests. We tested them, and `undelete`, on single recordings. We tested `POST /dvr/jobs/new` and `DELETE /dvr/jobs/{id}` on one airing. We did not test `skip` and `unskip`. After a delete, `GET /dvr/files/{id}` has `"Deleted": true`, and `GET /api/v1/episodes` does not include the recording.

| Request | Function |
|---|---|
| `PUT /dvr/files/{id}/playback_time/{seconds}` | Saves the resume position, in whole seconds. The web player sends it on a timer while it plays. |
| `PUT /dvr/files/{id}/watch`, `PUT /dvr/files/{id}/unwatch` | Marks a recording as watched or as not watched. The response is the file. |
| `DELETE /dvr/files/{id}` | Moves a recording to the trash. The response is the file. |
| `PUT /dvr/files/{id}/undelete` | Restores a recording from the trash. |
| `PUT /dvr/files/{id}/permanently_delete` | Deletes a recording permanently. The web UI asks first. |
| `POST /dvr/jobs/new` | Schedules one recording. The body is `{"Name", "Time", "Duration", "Channels", "Airing"}`. `Time` and `Duration` include the padding. `Airing` is the airing object of the guide. The response is the new job. |
| `DELETE /dvr/jobs/{id}` | Deletes a job. For a job of a pass, the app sends `skip` instead. We did not test if the pass makes a deleted job again. |
| `PUT /dvr/jobs/{id}/skip`, `PUT /dvr/jobs/{id}/unskip` | Skips a job of a pass, or records it again. The response is the job. |
| `PUT /devices/{DeviceID}/channels/{GuideNumber}/toggle_favorite` | Makes a channel of one source a favorite, or makes it not a favorite. The response is the channel of the source, with `Favorite` as the number 1 or 0. The guide has `Favorite` as `true` or `false`. We tested it on one channel. |
| `GET /dvr/rules` | The recording rules. A pass for a series has `EQ.SeriesID`. `EQ.Tags` is `"New"` for a pass of new episodes only. |
| `POST /dvr/rules/new` | Makes a rule. For a series pass, the web UI sends `{"Name", "Image", "EQ": {"SeriesID", "Tags": "New"}}`, and also `KeepOnly` and `KeepNum` from its own settings. Without `Tags`, the pass records all episodes. Tested: the server made the rule and scheduled the jobs of the series at once. A rule without `PaddingStart` and `PaddingEnd` has no padding. |
| `DELETE /dvr/rules/{id}` | Deletes a rule. The web UI asks first. Tested: the server also deleted the jobs of the rule that had not started. |
