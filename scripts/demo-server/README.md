# Demo server

`demo_server.py` is a demo Channels DVR server for screenshots and tests. All its data is made up: the channels, the guide, the recordings, the logos and the images. Use it in place of a real server, so that no real server details show in screenshots.

## Requirements

- Python 3.8 or later. The script uses only the standard library.
- `ffmpeg` on the `PATH`. The server makes the video streams with it.

## Start the server

```sh
python3 scripts/demo-server/demo_server.py
```

The server listens on `127.0.0.1:18089`. Use `--port` to change the port. To connect from another computer, use `--bind 0.0.0.0`. The server does not advertise itself on the network, so type its address in the app, for example `http://127.0.0.1:18089`.

## What it serves

- `/status`: the server name "Demo Server" and a version.
- `/dvr`: a recording padding of 1 minute before and 2 minutes after, and a disk with 1.24 TB free of 4 TB.
- About 14 channels with logos, HD flags and favorites, and one channel collection ("Weekend").
- A guide that starts one hour before the current half hour and continues for 10 hours. Some airings start before the guide window and some continue after it.
- Four upcoming recordings. Two of them are recording now. One belongs to a series pass.
- Four recorded shows with episodes. One episode has a saved position, and one is watched.
- A guide search: `/dvr/guide/search/groups?q=` finds the shows whose title has the text. `/dvr/guide/airings/{id}` gives the airings of a show that have not ended.
- An event stream at `/dvr/events/subscribe`. It sends one `hello` event and then stays open. The data does not change, so the stream sends no other events.
- A video stream for each channel and recording: color bars and a tone, in MPEG-2 in MPEG-TS.

The server changes nothing. PUT, POST and DELETE requests get an empty JSON answer. The server writes each PUT request to the standard error, so that a test can see the watch state that an app sends.

## Screenshots

Run the app with a separate test home folder. Its `config.json` must have only the demo server, for example:

```json
{"server_url": "http://127.0.0.1:18089", "server_name": "Demo Server"}
```

Capture only the window of the app, not the full screen.
