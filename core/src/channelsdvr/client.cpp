#include "twinlead/channelsdvr/client.hpp"

#include <ctime>

#include "twinlead/channelsdvr/parse.hpp"

namespace twinlead::channelsdvr {
namespace {

constexpr size_t kMaxErrorBodyLength = 512;

std::string trim_trailing_slash(std::string url)
{
    while (!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    return url;
}

const char* stream_suffix(StreamFormat format)
{
    return format == StreamFormat::Hls ? "/hls/master.m3u8" : "/stream.mpg";
}

}  // namespace

Client::Client(std::string base_url, std::shared_ptr<HttpTransport> transport)
    : base_url_(trim_trailing_slash(std::move(base_url)))
    , transport_(std::move(transport))
{
    if (!transport_) {
        throw std::invalid_argument("transport must not be null");
    }
}

std::string Client::get(const std::string& path) const { return send("GET", path); }

std::string Client::send(const std::string& method, const std::string& path, const std::string& body) const
{
    auto response =
        method == "GET" ? transport_->get(base_url_ + path) : transport_->send(method, base_url_ + path, body);
    if (response.status < 200 || response.status >= 300) {
        if (response.body.size() > kMaxErrorBodyLength) {
            response.body.resize(kMaxErrorBodyLength);
        }
        throw ApiError(response.status, path, std::move(response.body));
    }
    return std::move(response.body);
}

std::vector<GuideSearchGroup> Client::guide_search_groups(const std::string& text) const
{
    return parse::guide_search_groups(get("/dvr/guide/search/groups?q=" + escape_segment(text)));
}

std::vector<GroupAiring> Client::group_airings(const std::string& group_id) const
{
    return parse::group_airings(get("/dvr/guide/airings/" + escape_segment(group_id)));
}

ServerStatus Client::server_status() const { return parse::server_status(get("/status")); }

DvrStatus Client::dvr_status() const { return parse::dvr_status(get("/dvr")); }

std::vector<Channel> Client::channels() const { return parse::channels(get("/api/v1/channels")); }

std::vector<GuideChannel> Client::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    if (duration_seconds <= 0) {
        throw std::invalid_argument("duration_seconds must be more than zero");
    }
    return parse::guide(get(std::string("/devices/") + kAnyDevice + "/guide?time=" + std::to_string(start_unix_seconds) +
                            "&duration=" + std::to_string(duration_seconds)));
}

std::vector<GuideChannel> Client::guide_now() const
{
    return parse::guide(get(std::string("/devices/") + kAnyDevice + "/guide/now"));
}

std::vector<Show> Client::shows() const { return parse::shows(get("/api/v1/shows")); }

Show Client::show(const std::string& show_id) const { return parse::show(get("/api/v1/shows/" + escape_segment(show_id))); }

std::vector<Episode> Client::show_episodes(const std::string& show_id) const
{
    return parse::episodes(get("/api/v1/shows/" + escape_segment(show_id) + "/episodes"));
}

std::vector<Episode> Client::episodes() const { return parse::episodes(get("/api/v1/episodes")); }

Episode Client::episode(const std::string& episode_id) const
{
    return parse::episode(get("/api/v1/episodes/" + escape_segment(episode_id)));
}

std::vector<RecordingJob> Client::recording_jobs() const { return parse::recording_jobs(get("/dvr/jobs")); }

std::string Client::channel_stream_url(const std::string& channel_number, StreamFormat format,
                                       const std::string& device) const
{
    return base_url_ + "/devices/" + escape_segment(device) + "/channels/" + escape_segment(channel_number) + stream_suffix(format);
}

std::string Client::recording_stream_url(const std::string& file_id, StreamFormat format) const
{
    return base_url_ + "/dvr/files/" + escape_segment(file_id) + stream_suffix(format);
}

void Client::set_playback_time(const std::string& file_id, int seconds) const
{
    send("PUT", "/dvr/files/" + escape_segment(file_id) + "/playback_time/" + std::to_string(seconds < 0 ? 0 : seconds));
}

void Client::set_watched(const std::string& file_id, bool watched) const
{
    send("PUT", "/dvr/files/" + escape_segment(file_id) + (watched ? "/watch" : "/unwatch"));
}

void Client::delete_recording(const std::string& file_id) const { send("DELETE", "/dvr/files/" + escape_segment(file_id)); }

namespace {

// The default padding of the server. A new recording has no padding when the server does not
// give it.
RecordingPadding default_padding(const Client& client)
{
    try {
        return client.recording_settings().padding.value_or(RecordingPadding{});
    } catch (const std::exception&) {
        return {};
    }
}

}  // namespace

RecordingSettings Client::recording_settings() const { return parse::dvr_settings(get("/dvr")); }

RecordingJob Client::schedule_recording(const Airing& airing) const
{
    // A window of one second gives the airings that are on at the start time.
    std::string guide = get(std::string("/devices/") + kAnyDevice + "/guide?time=" + std::to_string(airing.time) +
                            "&duration=1");
    std::string body = parse::new_job_request(guide, airing, default_padding(*this), (int64_t)std::time(nullptr));
    if (body.empty()) {
        throw std::runtime_error("The guide of the server does not have this airing");
    }
    return parse::recording_job(send("POST", "/dvr/jobs/new", body));
}

void Client::cancel_recording(const std::string& job_id) const { send("DELETE", "/dvr/jobs/" + escape_segment(job_id)); }

RecordingJob Client::set_job_skipped(const std::string& job_id, bool skipped) const
{
    return parse::recording_job(send("PUT", "/dvr/jobs/" + escape_segment(job_id) + (skipped ? "/skip" : "/unskip")));
}

std::vector<RecordingRule> Client::recording_rules() const { return parse::recording_rules(get("/dvr/rules")); }

RecordingRule Client::create_series_pass(const Airing& airing, bool new_only) const
{
    if (airing.series_id.empty()) {
        throw std::invalid_argument("The airing has no series identifier");
    }
    return parse::recording_rule(
        send("POST", "/dvr/rules/new", parse::new_pass_request(airing, new_only, default_padding(*this))));
}

void Client::delete_rule(const std::string& rule_id) const { send("DELETE", "/dvr/rules/" + escape_segment(rule_id)); }

bool Client::toggle_favorite(const std::string& device_id, const std::string& number) const
{
    return parse::channel_favorite(
        send("PUT", "/devices/" + escape_segment(device_id) + "/channels/" + escape_segment(number) + "/toggle_favorite"));
}

std::vector<ChannelCollection> Client::channel_collections() const
{
    return parse::channel_collections(get("/dvr/collections/channels"));
}

ChannelCollection Client::set_collection_channel(const std::string& slug, const std::string& channel_id,
                                                 bool include) const
{
    // The web UI sends the full collection with the new list of channels. Get the collection
    // first, so that the request keeps the values that this client does not know.
    std::string path = "/dvr/collections/channels/" + escape_segment(slug);
    std::string body = parse::collection_with_channel(get(path), channel_id, include);
    send("PUT", path, body);
    return parse::channel_collection(body);
}

}  // namespace twinlead::channelsdvr
