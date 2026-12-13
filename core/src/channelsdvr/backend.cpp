#include "twinlead/channelsdvr/backend.hpp"

namespace twinlead::channelsdvr {

Backend::Backend(std::shared_ptr<Client> client) : client_(std::move(client)) {}

std::vector<GuideChannel> Backend::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    return client_->guide(start_unix_seconds, duration_seconds);
}

std::vector<ChannelCollection> Backend::channel_collections() const { return client_->channel_collections(); }

std::unique_ptr<LiveStream> Backend::open_channel(const GuideChannelInfo& channel) const
{
    return std::make_unique<LiveStream>(StreamRequest{client_->channel_stream_url(channel.number), {}});
}

}  // namespace twinlead::channelsdvr
