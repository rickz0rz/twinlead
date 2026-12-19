# Favorites, padding, conflicts and free space: research

Status: implemented in version 1.0, in twinlead and in the Xbox and Windows app. For the Jellyfin disk, the app also uses the recording path of the server when the recordings library has no match. Refer to `jellyfin::Client::recordings_disk()`.

This note is the research for two 1.0 items of twinlead and of the Xbox and Windows app:

- Item 6: favorite channels on Plex and Jellyfin servers.
- Item 7: recording padding, recording conflicts and free disk space.

The data came from these sources:

- Jellyfin: requests to a test server, and the Jellyfin source code.
- Plex: read requests to a server, and the Plex Web app that the server supplies.
- Channels DVR: read requests to a server.

The tests made no change on the Plex server or on the Channels DVR server. The tests changed the Jellyfin test server, and then removed each change.

## Summary

| Item | Channels DVR | Jellyfin | Plex |
|---|---|---|---|
| Favorite channels | In the app now | Per user, on the server | Per account, on plex.tv |
| Default padding | `/dvr` `padding` | Live TV settings (admin) | DVR settings |
| Padding of one recording | Series rule only | Each timer and series timer | Each subscription |
| Conflicts | Not in the job list (not found) | Not reported | `Conflicts` of a grab (not seen) |
| Free space | `/dvr` `disk` | `/System/Info/Storage` (admin) | Not available |

## Favorite channels

### Jellyfin

A favorite is user data of the channel item. Each user has a different list.

- Read: `GET /LiveTv/Channels?userId=<user>&isFavorite=true`. Each channel also has `UserData.IsFavorite`.
- Sort: `enableFavoriteSorting=true` puts the favorites first.
- Add: `POST /UserFavoriteItems/<channel id>?userId=<user>`. The answer is the user data, with `IsFavorite: true`.
- Remove: `DELETE /UserFavoriteItems/<channel id>?userId=<user>`.

All four requests passed on the test server.

### Plex

Plex keeps the favorite channels on plex.tv, not on the server. The list is for the account. It can have channels of more than one server.

- URL: `https://epg.provider.plex.tv/settings/favoriteChannels`.
- Headers: `X-Plex-Token` and `X-Plex-Provider-Version: 5.1`. The token of the server worked for the owner of the server.
- Read: `GET` gives `MediaContainer.FavoriteChannel`, a list of `{source, id, title, thumb, vcn}`.
  - `source` is `server://<machine identifier>/<epg identifier>`, for example `server://<id>/tv.plex.providers.epg.cloud:<n>`.
  - `id` is the channel key of the lineup, in the form `<lineup>-<channel>`. It is the same as `channelKey` in the channel mappings of the DVR.
- Change: `PUT` with the full list as a JSON body. Each entry has only `source`, `id`, `title`, `thumb` and `vcn`. Plex Web adds or removes one entry and sends all entries again.

Keep the entries of other sources when you send the list. The read test passed. The tests did not send a change, because a change needs the approval of the user.

## Padding

### Channels DVR

- Default: `GET /dvr` gives `padding: {start, end}`, in seconds, as text.
- A series rule has `PaddingStart` and `PaddingEnd`. A rule also has `Priority`.
- A job has no padding fields.

### Jellyfin

- Default: `GET /System/Configuration/livetv` gives `PrePaddingSeconds` and `PostPaddingSeconds`. Only an administrator can read it.
- `GET /LiveTv/Timers/Defaults?programId=<id>` gives a timer with the default padding.
- Each timer and each series timer has `PrePaddingSeconds`, `PostPaddingSeconds`, `IsPrePaddingRequired` and `IsPostPaddingRequired`.
- Set the padding of a new timer in the body of `POST /LiveTv/Timers`.
- Change it with `POST /LiveTv/Timers/<id>`, with the full timer as the body. For a series timer, use `POST /LiveTv/SeriesTimers/<id>`.
- The timer keeps the start time of the program. The padding does not change `StartDate`.

The tests on the test server created a timer with 120 and 300 seconds, changed the end padding to 600 seconds, and then cancelled the timer.

### Plex

- Default: the DVR settings in `GET /livetv/dvrs` have `startOffsetMinutes` and `endOffsetMinutes`.
- Each subscription has the same two settings. Read them with `GET /media/subscriptions/<key>`. The list `GET /media/subscriptions` has no settings.
- The template, `GET /media/subscriptions/template`, has the settings for a new subscription. twinlead sends them as `prefs[<id>]=<value>`.
- Plex Web changes a subscription with `PUT /media/subscriptions/<key>`. It sends all `prefs[<id>]` values, `includeGrabs=1` and `targetLibrarySectionID`.

The tests did not change a subscription.

## Conflicts

### Channels DVR

The job list has no conflict field. A job has `Failed`, `Error`, `Skipped` and `Dead`. The web app of the server can calculate conflicts from the tuners. This research did not find how.

### Jellyfin

The recording status has the values `ConflictedOk` and `ConflictedNotOk`. The source code does not set them. Thus Jellyfin does not report conflicts. When no tuner is free, the timer fails at its start time.

### Plex

- A grab operation in `GET /media/subscriptions/scheduled` has `status` and `error`.
- The status values in Plex Web are `scheduled`, `complete`, `error` and `postprocessing`.
- Plex Web reads `Conflicts.MediaGrabOperation` of a grab: the other grabs that need the same tuners. It asks for them with `includeGrabs=1`.
- The answer to a tune request can also have conflicts.

The server had no conflicts during the research. Thus the format of `Conflicts` is from Plex Web only.

## Free disk space

### Channels DVR

`GET /dvr` gives `disk: {free, total, used}`, in bytes.

### Jellyfin

`GET /System/Info/Storage` gives each folder of the server, with `FreeSpace` and `UsedSpace` in bytes.

- The `Libraries` list has the recordings library, with its folders.
- `-1` means that the server does not know the value, for example for a network folder.
- Only an administrator can read it. Other users get status 403.

### Plex

This research found no free-space value. A subscription has `storageTotal`: the bytes of its recordings. Ask with `GET /media/subscriptions/<key>`.
