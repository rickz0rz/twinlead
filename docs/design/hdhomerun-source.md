# Design: HDHomeRun without a DVR server

Status: proposal. The PSIP parser (`core/include/twinlead/hdhomerun/psip.hpp`) is implemented and tested. The rest is not implemented. It depends on the `Backend` interface in [server-backends.md](server-backends.md).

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

To get PSIP, the app must tune each RF channel and read the PSIP PIDs. A market with 10 RF channels needs some minutes, and the scan uses one tuner during that time.

#### Test results

A test in December 2026 used an HDHomeRun FLEX 4K with an antenna in a large US market. It read 13 RF channels.

- **Stream of one program:** `/auto/v<GuideNumber>` does not contain PSIP. The tuner sends only the PAT, the PMT, the video and the audio of the program. Thus the player cannot read the guide from the stream that it plays.
- **Stream of the full RF channel:** `/auto/ch<frequency in Hz>` contains all PSIP tables. libhdhomerun is not necessary. The frequency of a channel shows in `/status.json` while a tuner plays it.
- **Time:** all EIT sections arrived in about 10 seconds, and all ETT texts in about 20 seconds. A scan of 25 seconds for each RF channel is sufficient.
- **Text:** no station used Huffman compression.

The guide length that each station sent:

| Station | Virtual channels | Guide length | Descriptions |
|---|---|---|---|
| A | 7 (with one channel of a shared station) | 24 to 26 hours | 198 of 205 events |
| B | 9 | 24 to 26 hours | 264 of 269 events |
| C | 6 | 24 hours | All events |
| D | 7 (with 2 channels of a shared station) | 12 to 24 hours | 99 of 131 events |
| E | 5 | 12 to 15 hours | Yes |
| F | 5 | 12 to 13 hours | Yes |
| G | 7 | 12 to 15 hours | Most events |
| H | 5 (with one channel of a shared station) | 6 to 12 hours | Yes |
| I | 5 | 12 to 15 hours, but with dates 2 days in the past | Yes |
| J | 3 | The EIT tables exist, but contain no events | None |
| K, L | — | No reception at the time of the test | — |
| M | ATSC 3.0 | No PSIP | — |

Conclusions:

- PSIP is a good fallback. Most channels get 12 to 24 hours of titles and descriptions.
- PSIP is not a full guide. Some stations send 6 hours, one station sent old dates, and one station sent no events.
- The app must ignore events that are far from the current time, and show "No Guide Data" for a channel with no events.
- The data of many stations ends within 12 hours. The app must scan again some times each day.
- Several stations share one RF channel. The VCT of one RF channel can list the virtual channels of a different station number.

#### The parser

`channels::psip::Parser` reads the transport stream in pieces of any size. It reads the MGT first, and then the EIT and ETT tables that the MGT lists. It checks the CRC of each section, and drops a section when a packet is lost. It gives:

- The virtual channels: number, short name, source identifier and service type.
- The events: start time in UTC, duration, title, description and genre codes.
- The progress: the EIT sections and the texts that have arrived. A scan can stop when the EIT sections are complete and the texts stop changing.

To read a recording: `twinlead_probe --psip <file.ts>`.

### 2. The guide service of SiliconDust

SiliconDust has a guide API at `api.hdhomerun.com`. The `DeviceAuth` value of `discover.json` is the key. It gives 14 days of guide data, also as XMLTV. Forum posts describe it as a feature of the paid HDHomeRun DVR service. The app must check the account status, and must use this source only when SiliconDust permits it.

### 3. Schedules Direct

[Schedules Direct](https://www.schedulesdirect.org/) is a non-profit guide service for personal use. The user pays for an account (about 35 USD each year, to be confirmed). Jellyfin, Emby, MythTV and Tvheadend can use it.

- It has a JSON API. The app signs in with the user name and a SHA-1 hash of the password, and gets a token.
- The user adds lineups to the account, for example the antenna lineup of a postal code.
- It gives about 14 days of data, with descriptions, genres, series identifiers and images. Series identifiers make series passes possible in a later DVR feature.
- The data comes from Gracenote, the same source as many DVR servers.

To be confirmed before the design for this source starts:

- The terms for client apps. The service can ask that each app has its own identifier, and can limit the number of requests and of images each day.
- How the app matches a lineup to the channels of the tuner. The antenna lineup gives the virtual channel numbers, so the match by channel number is probably sufficient.

### 4. An XMLTV file from the user

The user can give the URL of an XMLTV file, for example from a guide service or from a tool on another computer. The app reads the file and matches its channels to the lineup by the channel number.

### Order

When more than one source is available, the app uses this order: Schedules Direct, SiliconDust service, XMLTV URL, PSIP. PSIP is the fallback, because it gives the least data and it uses a tuner. The user can also turn a source off.

## ATSC 3.0

ATSC 3.0 has a different guide: the ESG, in the ROUTE or MMT transport. Twinlead cannot play most ATSC 3.0 channels anyway, because of the DRM. ATSC 3.0 guide data is not part of this design.

## Cache

The app keeps the guide in a file in the cache folder, with the time of each source. At start, the app shows the saved guide at once. It reads PSIP again only when the saved data ends within 6 hours, and never while the player uses a tuner.

## Steps

1. **Test PSIP.** Done. See the test results.
2. **PSIP parser.** Done: `channels::psip::Parser`, with tests that build the tables in code.
3. **Live TV only.** An `HdhomerunBackend` with the lineup and the stream URL. The guide shows the channel names and "No Guide Data".
4. **PSIP guide.** A scan that finds the frequency of each station, reads each RF channel with a free tuner, and keeps the result in the cache.
5. **XMLTV URL.** An XMLTV parser, and a setting for the URL.
6. **Schedules Direct.** After the terms are clear.
7. **SiliconDust service.** Only if the account check is clear and the terms permit it.

## Open questions

- How does the scan find the frequency of each station? The test read `/status.json` while each station played for 2 seconds. Another method is to read the VCT of each frequency of the US channel plan. A frequency with no signal fails fast, so this takes about one minute.
- Does the scan disturb a user who watches on another device at the same time? The scan must use only a free tuner, and stop when a tuner is necessary.

## References

- ATSC A/65, Program and System Information Protocol (PSIP).
- SiliconDust documentation: https://github.com/Silicondust/documentation/wiki
- Schedules Direct: https://www.schedulesdirect.org/
- SiliconDust forum, XMLTV guide data: https://forum.silicondust.com/forum/viewtopic.php?p=354174
