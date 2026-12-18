// Functions that read JSON responses into models.
//
// The server can send null for a list, or leave out a key. The parse functions use an empty
// value for each of these. They throw nlohmann::json::exception when the JSON is not valid.

#pragma once

#include <string_view>
#include <vector>

#include "twinlead/models.hpp"

namespace twinlead::channelsdvr {

// GET /dvr/guide/search/groups: a show that the guide search found.
struct GuideSearchGroup {
    std::string id;
    std::string name;
};

// GET /dvr/guide/airings/{id}: an airing of a show, with the channel numbers that show it.
struct GroupAiring {
    Airing airing;
    std::vector<std::string> channels;  // Airing::channel first, then the others, with no repeats.
};

}  // namespace twinlead::channelsdvr

namespace twinlead::channelsdvr::parse {

std::vector<GuideSearchGroup> guide_search_groups(std::string_view json);
std::vector<GroupAiring> group_airings(std::string_view json);

ServerStatus server_status(std::string_view json);
DvrStatus dvr_status(std::string_view json);
std::vector<Channel> channels(std::string_view json);
std::vector<Show> shows(std::string_view json);
Show show(std::string_view json);
std::vector<Episode> episodes(std::string_view json);
Episode episode(std::string_view json);
std::vector<GuideChannel> guide(std::string_view json);
std::vector<RecordingJob> recording_jobs(std::string_view json);
RecordingJob recording_job(std::string_view json);
std::vector<RecordingRule> recording_rules(std::string_view json);
RecordingRule recording_rule(std::string_view json);
std::vector<ChannelCollection> channel_collections(std::string_view json);
ChannelCollection channel_collection(std::string_view json);
// The collection JSON with the channel added to the end of its items, or removed from them. The
// other values of the collection stay the same.
std::string collection_with_channel(std::string_view collection_json, const std::string& channel_id, bool include);
// The Favorite value of a channel of a source, as PUT .../toggle_favorite returns it.
bool channel_favorite(std::string_view json);

// The default padding and the disk of GET /dvr: "padding": {"start", "end"} in seconds as text,
// and "disk": {"free", "total", "used"} in bytes.
RecordingSettings dvr_settings(std::string_view json);

// The body of POST /dvr/rules/new for a pass of the series of an airing, as the web UI sends it,
// with the padding of the server.
std::string new_pass_request(const Airing& airing, bool new_only, const RecordingPadding& padding = {});

// The body of POST /dvr/jobs/new for an airing: {Name, Time, Duration, Channels, Airing}. The
// Airing value is the object from guide_json with the same channel and start time, unchanged.
// As in the web UI, Time and Duration include the padding. An airing that started before now
// gets no start padding. Returns an empty string when guide_json does not have the airing.
std::string new_job_request(std::string_view guide_json, const Airing& airing, const RecordingPadding& padding = {},
                            int64_t now = 0);

}  // namespace twinlead::channelsdvr::parse
