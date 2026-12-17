#include "twinlead/channelsdvr/backend.hpp"

namespace twinlead::channelsdvr {
namespace {

// The recordings of the DVR. Each id is a DVR file identifier.
class DvrRecordings : public twinlead::Recordings {
public:
    explicit DvrRecordings(std::shared_ptr<Client> client) : client_(std::move(client)) {}

    RecordingList list() const override { return {client_->shows(), client_->episodes()}; }

    StreamRequest stream(const Episode& episode) const override
    {
        return StreamRequest{client_->recording_stream_url(episode.id, client_->stream_format()), {}};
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

std::unique_ptr<LiveStream> Backend::open_channel(const GuideChannelInfo& channel) const
{
    return std::make_unique<LiveStream>(StreamRequest{client_->channel_stream_url(channel.number, client_->stream_format()), {}});
}

}  // namespace twinlead::channelsdvr
