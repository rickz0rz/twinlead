# Video preview in the guide

Status: built. It is not tested on a Switch console yet (see [Risks](#risks)).

## Goal

When the user goes back from the player to the guide, live TV continues in a small preview. The preview is in the lower-left corner of the guide, next to the program details. The user can browse the guide while the channel plays. Windows Media Center has the same behavior.

A theme turns the preview on. MC7 and MCXP have the preview. In MCXP, it takes the place of the program picture while it plays. In the other themes, the player stops when the user goes back to the guide.

## Decisions

1. **Sound.** The sound stays on in the guide.
2. **Recordings.** Only live TV uses the preview. A recording stops when its player closes, in all themes.

## Design

### The playback session

`PlaybackSession` (`app/src/player/playback_session.cpp`) owns the playback. There is one session for the life of the app. The player screen and the guide read their state from it. The session owns:

- the `PlayQueue` and the current index
- the `LiveStream` of the server, and the check that stops a channel that opens too late
- the `LiveTimeline`: the pause, and the place behind live
- the reports of the live stream, and the watch position of a recording
- the events of `MpvPlayer`: the end and the failure of a stream

The main loop calls `PlaybackSession::updateActive()` after each frame. Thus the reports continue on all screens.

`PlayerView` has the on-screen display, the options, the skip prompt and the technical information.

### From the player to the guide

B in the player closes the player screen. The session continues in the preview when all of these are true:

- The theme has the preview.
- A live channel plays or opens, without an error.
- The guide is directly below the player. From On Now, the search and the library, B stops the playback.

Otherwise, the session stops and the tuner becomes free.

When the player screen opens for the channel of the preview, the session keeps its stream. The server does not open the channel again, and the pause and the place behind live stay.

### The drawing

`MpvPlayer::renderImage()` draws the video into a texture that has the size of the preview. NanoVG then draws the texture as an image. `PreviewView` shows it in the place of the details image.

The first proposal used the margins of mpv (`video-margin-ratio-left` and the others) and a hole in the backdrop. The texture is better for these reasons:

- mpv draws only the small picture, and not the full window.
- The backdrop has gradients and glows that go past the edges of the preview. NanoVG cannot cut a hole in them correctly.
- The captions get the correct size without more settings.

On a screen without the preview, `MpvPlayer::skipUnusedFrame()` tells mpv to drop the frame. Without this call, mpv waits for a drawing of each frame.

### Controls

| Button | Where | Result |
| --- | --- | --- |
| B | Player | Go back to the guide. The video continues in the preview. |
| X, or a tap on the preview | Guide, on the channel that plays | Show the player at full size, with the same stream. |
| Right stick (F on a computer) | Guide, any row | Show the player at full size, with the same stream. A label at the bottom of the preview shows the button. The hint bar does not show it. |
| X | Guide, on another channel | Play that channel. The old live stream stops first. |
| A | Guide | Show the details of the program, as without the preview. "Watch Live" also keeps the stream. |
| − | Guide | Stop. Without the preview, − opens the library. |

### Other cases

- **Other screens.** The sound continues on the library, the search, the settings and the details. Only the guide shows the picture.
- **The stream ends or fails.** The session stops, and the preview goes away. A failure also shows a notification.
- **The stream ends behind live.** The session opens the channel again, as in the player.
- **A recording starts.** The session stops the live stream and plays the recording.
- **The theme or the server changes.** The session stops when the new theme has no preview, and when the server changes.
- **The app exits.** The session stops the live stream before the app closes. Borealis drops the tasks that start during the exit, so this request does not use a task.
- **The screen dimming.** The screen stays on while the session is active.

## Risks

- **Performance on the Switch.** The Switch decodes the video and draws the guide in the same frames. Test it on a console before a release.
- **Applet mode on the Switch.** The app has only 2 network sessions, and the stream uses one. The images of the guide can load slowly.
- **The tuner stays in use** while the user browses the guide. This is the expected behavior.
