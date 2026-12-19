# Design: more than one kind of server

Status: implemented for Channels DVR, Jellyfin and Plex (version 1.0). `Backend` has the guide, live TV, the recordings, the recording rules, the search, the favorites, the recording settings and the live updates. A few screens still use `channels_dvr()` for features that only Channels DVR has. Emby and HDHomeRun are not started.

## Goal

twinlead connects only to Channels DVR. This design lets the app also connect to Jellyfin, Emby and Plex. It also prepares for a source without a DVR server, such as an HDHomeRun tuner (see [hdhomerun-source.md](hdhomerun-source.md)).

The first step changes no behavior. It puts Channels DVR behind an interface. Each new server type is a separate step after that.

## Current state

- The core library is in `core/`. It does not use Borealis. Before this design, it was in `channels/` and had only the Channels DVR client.
- `twinlead::channelsdvr::Client` has about 25 methods. The app calls them from 7 files: `main.cpp`, `app_config.cpp`, the guide view, the recordings view and the activities for the channel, the program and the player.
- The model types (`Channel`, `Airing`, `Episode`, `RecordingJob` and others) come from the JSON of Channels DVR. Some fields exist only in Channels DVR, for example the commercial markers and the channel collections.
- The guide filters (HD, SD, favorites, movies, sports, news, kids, drama) use fields of the airing, such as the genres and the categories.

## Design

### The library

The `core/` folder is the library for all server types. The shared parts use the namespace `twinlead`. Each server type has its own namespace, for example `twinlead::channelsdvr` and `twinlead::plex`.

- `core/include/twinlead/models.hpp` keeps the model types. Fields that only one server type has become optional, or move to a capability.
- A new `core/include/twinlead/backend.hpp` declares the abstract class `Backend`.
- Each server type has its own folders, for example `core/include/twinlead/plex/` and `core/src/plex/`. The folders for Channels DVR, Jellyfin, Plex and HDHomeRun exist.
- Each server type has its own tests and its own JSON fixtures in `tests/fixtures/<type>/`.

### The Backend class

The interface has the operations that the app uses now. The names are not final.

| Group | Operations |
|---|---|
| Server | `info()`: the name, the version and the capabilities. |
| Channels | `channels()`, `guide(start, duration)`, `guide_now()`. |
| Live TV | `channel_stream(channel)`: a URL and HTTP headers for mpv. |
| Recordings | `shows()`, `show_episodes(show)`, `episode(id)`, `recording_stream(episode)`. |
| Progress | `set_playback_time(episode, seconds)`, `set_watched(episode, watched)`. |
| Delete | `delete_recording(episode)`. |
| Schedule | `recording_jobs()`, `schedule_recording(airing)`, `cancel_recording(job)`, `set_job_skipped(job, skipped)`. |
| Passes | `recording_rules()`, `create_series_pass(airing, new_only)`, `delete_rule(rule)`. |
| Favorites | `toggle_favorite(channel)`. |
| Collections | `channel_collections()`, `set_collection_channel(collection, channel, include)`. |

A stream is a URL and a list of HTTP headers, not only a URL. Plex and Jellyfin need an access token. mpv can send headers with the `http-header-fields` option. A header is better than a token in the URL, because the URL goes into the log.

The app keeps one `std::shared_ptr<Backend>`. The function `client()` in `app_config.cpp` returns it in place of `channels::Client`.

### Capabilities

Each server type supports a different set of features. `info()` gives a set of capability flags. The UI shows a button or a menu item only when the server has the capability.

| Capability | Channels DVR | Jellyfin and Emby | Plex | HDHomeRun only |
|---|---|---|---|---|
| Guide | Yes | Yes | Yes, to be confirmed | Partial (see the HDHomeRun design) |
| Live TV | Yes | Yes | Yes | Yes |
| Recordings | Yes | Yes | Yes | No |
| Schedule a recording | Yes | Yes (timers) | Yes, to be confirmed | No |
| Series passes | Yes | Yes (series timers) | Yes, to be confirmed | No |
| Favorites | Yes | Yes | No, to be confirmed | No |
| Channel collections | Yes | No | No | No |
| Commercial markers | Yes | No | Partial (Plex can mark commercials) | No |
| Save the watch position | Yes | Yes | Yes | No |
| Server discovery | Bonjour | UDP broadcast on port 7359 | GDM, or the plex.tv server list | UDP broadcast on port 65001 |

"To be confirmed" means that the official documentation must be read before the design for that server type starts.

### Sign-in

Channels DVR needs no sign-in. The other server types need a token.

- **Jellyfin and Emby:** a user name and a password, or Quick Connect. With Quick Connect, the app shows a code. The user enters the code in a signed-in Jellyfin app. The Switch has a bad text input, so Quick Connect is the preferred method.
- **Plex:** the PIN sign-in of plex.tv. The app shows a code. The user enters it at plex.tv/link. The app then gets a token for the user, and the list of the servers of the user.

The config file keeps the token. On the Switch, the file is on the SD card and is not encrypted. The README must tell the user this.

### The config file

The config file gets a `server_type` value: `channels`, `jellyfin`, `emby` or `plex`. A missing value means `channels`, so an old config file continues to work. A token goes in a `server_token` value. The Jellyfin and Plex user identifiers go in `server_user`.

The first version kept one server. Since version 1.0, the `servers` list keeps each server that the user used, with its sign-in.

### The server screen

The first screen is "Choose a Server". It has one item for each server type. Each item opens the screen of that type:

- "Channels DVR Server" lists the servers that Bonjour finds. "Enter Address" takes the address of a server.
- "Jellyfin" lists the Jellyfin servers that the UDP discovery finds, then opens the Quick Connect screen.
- "Plex Media Server" opens the Plex sign-in screen.

A new server type adds one item and one screen. The detail text of an item shows the name of the current server of that type. After the app saves a server, it closes "Choose a Server" and the screens above it.

### Text in the UI

Many messages name "Channels DVR Server", for example "Couldn't reach Channels DVR Server at {}". With more than one server type, a message uses the name of the server type, or the word "server". The i18n strings get a `{}` for the name of the server type.

## Steps

1. **Interface only.** Done for most features. `core/include/twinlead/backend.hpp` has `Backend` with `guide()`, `channel_collections()` and `open_channel()`. `open_channel()` gives a `LiveStream` with a URL, the header lines, `report()` and `stop()`. `channels_dvr()` gives the Channels DVR client for the other features, and null for the other server types. The app uses `backend()` for the guide and the player, and `client()` for the Channels DVR features. To do: move the other features into `Backend`.
   The first proposal was: Add `Backend`, and move `channels::Client` behind it as `ChannelsDvrBackend`. The app uses `Backend` everywhere. The tests for Channels DVR do not change. The app must work the same as before. One beta release.
2. **Capabilities in the UI.** The views read the capabilities, and hide what the server does not have. Test with a fake backend that has no capabilities.
3. **Jellyfin.** Discovery, Quick Connect, the guide, live TV, recordings, timers. Done. Refer to [jellyfin-backend.md](jellyfin-backend.md).
4. **Emby.** Small changes to the Jellyfin backend, if the APIs are still almost the same.
5. **Plex.** Done. Refer to [plex-backend.md](plex-backend.md) for the design and the test results.
6. **HDHomeRun only.** See [hdhomerun-source.md](hdhomerun-source.md).

## Open questions

- **Plex terms:** do the Plex terms permit a third-party client? Plex must not be shown as the maker or supporter of twinlead, for the same reason as Fancy Bits.
- **Plex guide:** answered. The server sends the guide of its cloud guide service to the client. Refer to [plex-backend.md](plex-backend.md).
- **Plex playback:** answered. A live channel needs a tune request, and the player sends a timeline request each 10 seconds. Refer to [plex-backend.md](plex-backend.md).
- **Jellyfin images:** Jellyfin gives image tags, not URLs. The image cache must make the URL from the item identifier and the tag. The cache key must include the server.
- **Guide size:** Channels DVR sends the guide for all channels in one response. Jellyfin and Plex can page the guide. The guide view must not ask for more than it shows.
- **Text of the UI:** the UI text follows the wording of the Channels apps now. With more server types, some text must become neutral.

## References

- Plex Media Server API: https://developer.plex.tv/ (published in September 2025)
- Jellyfin API: the OpenAPI page of a Jellyfin server, at `/api-docs/swagger`
- Emby Live TV API: https://dev.emby.media/doc/restapi/Live-TV.html
- Channels DVR API, as the app uses it: [../channels-dvr-api.md](../channels-dvr-api.md)
