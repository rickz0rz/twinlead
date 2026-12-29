// Data models for the Channels DVR HTTP API.
//
// The /api/v1 endpoints use snake_case names and Unix milliseconds.
// The /devices and /dvr endpoints use PascalCase names and Unix seconds.
// Refer to docs/channels-dvr-api.md for the endpoints.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <tuple>
#include <vector>

namespace twinlead {

// GET /status
struct ServerStatus {
    std::string name;
    std::string version;
    std::string os;
    std::string arch;
    std::string subscription;
    int local_port = 0;
    std::map<std::string, bool> features;
};

// GET /dvr. This is a subset of the fields.
struct DvrStatus {
    bool enabled = false;
    std::string status;  // For example "running".
    bool busy = false;
    int clients = 0;
    int files = 0;
    int jobs = 0;
    // The key is the activity name. The value is a text that a person can read.
    std::map<std::string, std::string> activity;
};

// GET /api/v1/channels
struct Channel {
    std::string id;
    std::string number;  // The guide number, for example "4.1". Use it to make a live stream URI.
    std::string name;
    std::string logo_url;
    std::string source_name;
    std::string station_id;
    bool hd = false;
    bool hidden = false;
};

// GET /api/v1/shows
struct Show {
    std::string id;
    std::string name;
    std::string summary;
    std::string image_url;
    std::optional<int> release_year;
    std::vector<std::string> genres;
    std::vector<std::string> categories;
    std::vector<std::string> cast;
    int episode_count = 0;
    int number_unwatched = 0;
    bool favorited = false;
    int64_t last_recorded_at_ms = 0;
    int64_t created_at_ms = 0;
};

// GET /api/v1/episodes. The id is also the DVR file identifier for playback.
struct Episode {
    std::string id;
    std::string show_id;
    std::string program_id;
    std::string channel;
    std::string title;
    std::string episode_title;
    std::string event_title;
    std::optional<int> season_number;
    std::optional<int> episode_number;
    std::string summary;
    std::string full_summary;
    std::string content_rating;
    std::string image_url;
    std::string thumbnail_url;  // An absolute URI on the server.
    // The path of the media file on a Plex server, for example "/library/parts/1/2/file.ts".
    // Empty for Channels DVR, where the id gives the file.
    std::string media_key;
    double duration = 0;        // Seconds.
    double playback_time = 0;   // The resume position, in seconds.
    std::string original_air_date;
    std::vector<std::string> genres;
    std::vector<std::string> tags;
    std::vector<std::string> categories;
    std::vector<std::string> cast;
    std::vector<std::string> directors;
    // A flat list of start and end pairs, in seconds. Use commercial_breaks() to read them as pairs.
    std::vector<double> commercials;
    bool watched = false;
    bool favorited = false;
    bool completed = false;  // False while the recording continues.
    bool processed = false;  // True when commercial detection is complete.
    bool corrupted = false;
    int64_t created_at_ms = 0;

    // The commercial breaks as start and end pairs, in seconds. An odd last value is ignored.
    std::vector<std::pair<double, double>> commercial_breaks() const;
};

// One airing of a program on a channel.
struct Airing {
    std::string source;   // For example "tms" or "placeholder".
    std::string channel;  // The channel number.
    int64_t time = 0;     // The start time, in Unix seconds.
    int duration = 0;     // Seconds.
    std::string title;
    std::string episode_title;
    std::string event_title;
    std::string summary;
    std::string original_date;  // For example "1965-11-12". Empty when not known.
    std::string image;
    std::string series_id;
    std::string program_id;
    std::string movie_id;
    std::optional<int> season_number;
    std::optional<int> episode_number;
    std::optional<int> release_year;
    std::string content_rating;
    std::vector<std::string> categories;
    std::vector<std::string> genres;
    std::vector<std::string> tags;
    std::vector<std::string> cast;

    int64_t ends_at() const { return time + duration; }
    bool is_on_at(int64_t unix_seconds) const { return unix_seconds >= time && unix_seconds < ends_at(); }
};

struct GuideChannelInfo {
    std::string id;         // ChannelID. Channel collections use it.
    std::string device_id;  // DeviceID: the source of the channel, for example a tuner or an M3U source.
    std::string number;
    std::string name;
    std::string call_sign;
    // A longer name. Only some sources, for example M3U sources, have it.
    std::string title;
    std::string image;
    std::string station;
    bool hd = false;
    bool hidden = false;
    bool favorite = false;
};

// Display numbers can be the same on two DVRs. Use the number only for a channel without an ID.
using ChannelKey = std::tuple<std::string, std::string, std::string>;

inline ChannelKey channel_key(const GuideChannelInfo& channel)
{
    return {channel.device_id, channel.id, channel.id.empty() ? channel.number : std::string{}};
}

// Adds the airings of more that do not overlap an airing in the list, and keeps the list in time
// order. airings must be in time order. A request that starts inside an airing gives that airing
// again, so the function skips it. The new airings can also fill a gap in the list. Returns the
// number of airings that it added.
size_t merge_airings(std::vector<Airing>& airings, std::vector<Airing> more);

// The end of the last airing, in Unix seconds. 0 when there is no airing.
int64_t airings_end(const std::vector<Airing>& airings);

// An airing that a guide search found, with the channel that shows it.
struct GuideSearchResult {
    GuideChannelInfo channel;
    Airing airing;
};

// GET /devices/ANY/guide: one channel and its airings.
struct GuideChannel {
    GuideChannelInfo channel;
    std::vector<Airing> airings;
};

// GET /dvr/jobs: a scheduled recording.
struct RecordingJob {
    std::string id;
    std::string name;
    int64_t time = 0;  // The start time with padding, in Unix seconds.
    int duration = 0;  // The length with padding, in seconds.
    std::vector<std::string> channels;  // The channels that can record the airing, in order of preference.
    std::string rule_id;
    std::string file_id;  // Empty until the recording starts.
    bool skipped = false;
    bool failed = false;
    std::string error;
    // True when the server reports that no tuner may be free for the job (Plex and Jellyfin).
    bool conflict = false;
    std::optional<Airing> airing;
    // For Plex and Jellyfin: the GuideChannelInfo::id and the name of the channel. Empty for
    // Channels DVR, which finds the channel from its number.
    std::string channel_id;
    std::string channel_name;
    // For Plex: the subscription of the job. Empty for the other server types.
    std::string subscription_id;
    // IDs of the channels that can record the airing at this time, when the server gives them.
    std::vector<std::string> channel_ids;

    // True when this job records the airing: the same start time, on one of the job channels.
    // The web UI of the server uses the same test.
    bool records(const Airing& other, const std::string& id = {}) const
    {
        if (!airing || airing->time != other.time) {
            return false;
        }
        if (!id.empty() && !channel_ids.empty()) {
            for (const auto& channel : channel_ids) {
                if (channel == id) return true;
            }
            return false;
        }
        for (const auto& number : channels) {
            if (number == other.channel) {
                return true;
            }
        }
        return airing->channel == other.channel;
    }
};

// GET /dvr/rules: a recording rule. The apps call a rule for a series a "pass".
struct RecordingRule {
    std::string id;
    std::string name;
    std::string image;
    std::string series_id;  // EQ.SeriesID. Empty for a rule that is not for one series.
    bool new_only = false;  // EQ.Tags is "New": the rule records only new episodes.
    bool paused = false;
    int num_jobs = 0;
};

// GET /dvr/collections/channels: a channel collection, a list of channels that a person made in
// the web UI of the server.
struct ChannelCollection {
    std::string slug;
    std::string name;
    std::vector<std::string> channel_ids;  // GuideChannelInfo::id values, in the order of the collection.
};

// The padding that the server adds to a new recording, in seconds.
struct RecordingPadding {
    int start_seconds = 0;
    int end_seconds = 0;
};

// The space of the disk of the recordings, in bytes.
struct DiskSpace {
    int64_t free = 0;
    int64_t total = 0;
};

struct RecordingSettings {
    std::optional<RecordingPadding> padding;
    std::optional<DiskSpace> disk;
};

}  // namespace twinlead
