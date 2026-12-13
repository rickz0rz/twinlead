# Design: HDHomeRun without a DVR server

Status: proposal. Nothing in this document is implemented. It depends on the `Backend` interface in [server-backends.md](server-backends.md).

## Goal

Some users have an HDHomeRun tuner but no DVR server. This design lets Twinlead use the tuner directly, for live TV with a guide. There are no recordings, because there is no DVR.

## The tuner API

An HDHomeRun has a small HTTP API on the local network:

| Request | Result |
|---|---|
| `GET http://<tuner>/discover.json` | The model, the number of tuners, `DeviceID`, `DeviceAuth` and `LineupURL`. |
| `GET http://<tuner>/lineup.json` | The channels: `GuideNumber`, `GuideName`, `URL`, and flags such as `HD` and `DRM`. |
| `GET http://<tuner>:5004/auto/v<GuideNumber>` | The MPEG transport stream of the channel. The tuner selects a free tuner. |

The app finds tuners with a UDP broadcast on port 65001, or the user types the address.

Live TV needs only `lineup.json` and the stream URL. mpv plays the stream as it plays a Channels DVR stream. The FFmpeg patch for the captions also applies.

A channel with `DRM` set (most ATSC 3.0 channels that use A3SA encryption) cannot play in Twinlead. The guide must hide these channels, or show them as not available.

## Guide data

The tuner gives the channels, but not the guide. There are three sources.

### 1. PSIP from the broadcast (ATSC 1.0)

Each ATSC 1.0 station sends guide data in the PSIP tables of the transport stream (ATSC A/65):

- The **VCT** lists the virtual channels of the RF channel, for example 2.1 to 2.6.
- Each **EIT** table gives the events (programs) for 3 hours: EIT-0 is now to 3 hours, EIT-1 is the next 3 hours, and so on. A station must send EIT-0 to EIT-3 (12 hours). It can send up to EIT-127 (16 days). Most stations send between 12 hours and a few days.
- The **ETT** tables give an extended text for an event, for example a description. The ETT is optional, and many stations send short text or no text.
- The **MGT** gives the PIDs of the EIT and ETT tables.

What PSIP does not give:

- No images.
- No series identifier, so no series passes, and no "new episode" flag that is always correct.
- Genres only when the station sends the optional genre descriptor.
- Only the channels of one station on each RF channel.

To get PSIP, the app must tune each RF channel and read the PSIP PIDs. The short EIT tables repeat every few seconds. The later EIT tables can repeat once each minute. Thus one RF channel needs between 10 seconds and 1 minute. A market with 10 RF channels needs some minutes, and the scan uses one tuner during that time.

To test first:

- Does the HTTP stream of one program (`/auto/v<GuideNumber>`) include the PSIP PIDs? If not, does a stream of the full RF channel (`/auto/ch<frequency>`) include them?
- If the HTTP API cannot give PSIP, libhdhomerun can set a PID filter on one tuner and stream to the app with UDP. libhdhomerun is LGPL. It must build for the Switch.

### 2. The guide service of SiliconDust

SiliconDust has a guide API at `api.hdhomerun.com`. The `DeviceAuth` value of `discover.json` is the key. It gives 14 days of guide data, also as XMLTV. Forum posts describe it as a feature of the paid HDHomeRun DVR service. The app must check the account status, and must use this source only when SiliconDust permits it.

### 3. An XMLTV file from the user

The user can give the URL of an XMLTV file, for example from a guide service or from a tool on another computer. The app reads the file and matches its channels to the lineup by the channel number.

### Order

When more than one source is available, the app uses this order: SiliconDust service, XMLTV URL, PSIP. PSIP is the fallback, because it gives the least data and it uses a tuner.

## ATSC 3.0

ATSC 3.0 has a different guide: the ESG, in the ROUTE or MMT transport. Twinlead cannot play most ATSC 3.0 channels anyway, because of the DRM. ATSC 3.0 guide data is not part of this design.

## Cache

The app keeps the guide in a file in the cache folder, with the time of each source. At start, the app shows the saved guide at once. It reads PSIP again only when the saved data ends within 6 hours, and never while the player uses a tuner.

## Steps

1. **Test PSIP.** A test program in `channels_probe` tunes one RF channel and prints the VCT and the EIT events. This shows how much data the local stations send.
2. **Live TV only.** An `HdhomerunBackend` with the lineup and the stream URL. The guide shows the channel names and "No Guide Data".
3. **PSIP guide.** A PSIP parser in the library, with tests that use a recorded transport stream.
4. **XMLTV URL.** An XMLTV parser, and a setting for the URL.
5. **SiliconDust service.** Only if the account check is clear and the terms permit it.

## Open questions

- Does `/auto/v<GuideNumber>` include the PSIP PIDs, or only the PIDs of the program?
- How many days of EIT do the local stations send?
- Does the scan disturb a user who watches on another device at the same time? The scan must use only a free tuner, and stop when a tuner is necessary.
- Can the app read PSIP from the stream that the player already plays? Then the guide of the channel on screen updates at no cost.

## References

- ATSC A/65, Program and System Information Protocol (PSIP).
- SiliconDust documentation: https://github.com/Silicondust/documentation/wiki
- SiliconDust forum, XMLTV guide data: https://forum.silicondust.com/forum/viewtopic.php?p=354174
