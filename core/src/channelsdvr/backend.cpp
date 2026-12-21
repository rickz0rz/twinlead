#include "twinlead/channelsdvr/backend.hpp"

#include <ctime>
#include <future>
#include <map>

#include "twinlead/search.hpp"

namespace twinlead::channelsdvr {
namespace {

// The URL format of the server for a stream format of the app.
StreamFormat channels_format(twinlead::StreamFormat format)
{
    return format == twinlead::StreamFormat::Transcoded ? StreamFormat::Hls : StreamFormat::MpegTs;
}

// The recordings of the DVR. Each id is a DVR file identifier.
class DvrRecordings : public twinlead::Recordings {
public:
    explicit DvrRecordings(std::shared_ptr<Client> client) : client_(std::move(client)) {}

    RecordingList list() const override { return {client_->shows(), client_->episodes()}; }

    StreamRequest stream(const Episode& episode) const override
    {
        return StreamRequest{client_->recording_stream_url(episode.id), {}};
    }

    // Sends no request. "Transcoded" is the HLS stream of the server.
    std::unique_ptr<LiveStream> open(const Episode& episode, twinlead::StreamFormat format) const override
    {
        return std::make_unique<LiveStream>(
            StreamRequest{client_->recording_stream_url(episode.id, channels_format(format)), {}});
    }

    void set_position(const std::string& episode_id, int seconds, int duration_seconds) const override
    {
        (void)duration_seconds;
        client_->set_playback_time(episode_id, seconds);
    }

    void set_watched(const std::string& episode_id, bool watched) const override
    {
        client_->set_watched(episode_id, watched);
        if (!watched) {
            // The server keeps the position after "unwatch".
            client_->set_playback_time(episode_id, 0);
        }
    }

    bool can_delete() const override { return true; }

    // The recording goes to the trash of the server.
    void delete_recording(const std::string& episode_id) const override { client_->delete_recording(episode_id); }

private:
    std::shared_ptr<Client> client_;
};

}  // namespace

Backend::Backend(std::shared_ptr<Client> client)
    : client_(std::move(client)), recordings_(std::make_shared<DvrRecordings>(client_))
{
}

std::vector<GuideChannel> Backend::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    return client_->guide(start_unix_seconds, duration_seconds);
}

std::vector<ChannelCollection> Backend::channel_collections() const { return client_->channel_collections(); }

std::vector<GuideSearchResult> Backend::search_guide(const std::string& text) const
{
    // The most shows to get airings for, and the requests at the same time.
    constexpr size_t kMaxShows = 8;
    constexpr size_t kParallel = 4;
    auto query = trim_search_text(text);
    if (query.size() < kMinSearchLength) {
        return {};
    }
    auto groups = client_->guide_search_groups(query);
    if (groups.size() > kMaxShows) {
        groups.resize(kMaxShows);
    }
    std::map<std::string, GuideChannelInfo> channels;
    for (auto& entry : client_->guide_now()) {
        if (!entry.channel.hidden) {
            channels.emplace(entry.channel.number, std::move(entry.channel));
        }
    }
    std::vector<GuideSearchResult> results;
    for (size_t first = 0; first < groups.size(); first += kParallel) {
        std::vector<std::future<std::vector<GroupAiring>>> requests;
        for (size_t i = first; i < groups.size() && i < first + kParallel; i++) {
            auto client = client_;
            auto id = groups[i].id;
            requests.push_back(std::async(std::launch::async, [client, id]() { return client->group_airings(id); }));
        }
        for (auto& request : requests) {
            std::vector<GroupAiring> airings;
            try {
                airings = request.get();
            } catch (const std::exception&) {
                continue;
            }
            for (auto& entry : airings) {
                for (const auto& number : entry.channels) {
                    auto found = channels.find(number);
                    if (found != channels.end()) {
                        GuideSearchResult result;
                        result.channel = found->second;
                        result.airing = std::move(entry.airing);
                        result.airing.channel = number;
                        results.push_back(std::move(result));
                        break;
                    }
                }
            }
        }
    }
    return finish_guide_search(std::move(results), (int64_t)std::time(nullptr));
}

std::unique_ptr<LiveStream> Backend::open_channel(const GuideChannelInfo& channel, twinlead::StreamFormat format) const
{
    return std::make_unique<LiveStream>(StreamRequest{client_->channel_stream_url(channel.number, channels_format(format)), {}});
}

}  // namespace twinlead::channelsdvr
