#include "twinlead/jellyfin/backend.hpp"

#include <map>

namespace twinlead::jellyfin {
namespace {

// The time that the backend keeps the channels.
constexpr auto kChannelLifetime = std::chrono::minutes(30);

// A live stream on a Jellyfin server. The server keeps the tuner until close().
class JellyfinStream : public twinlead::LiveStream {
public:
    JellyfinStream(std::shared_ptr<Client> client, LiveSession session)
        : twinlead::LiveStream(client->live_stream(session)), client_(std::move(client)), session_(std::move(session))
    {
    }

    bool needs_reports() const override { return true; }

    void report(bool paused, int64_t position_ms) override
    {
        // The first report starts the playback session. The server then shows it in its dashboard.
        PlayState state = paused ? PlayState::Paused : PlayState::Playing;
        if (!started_) {
            state = PlayState::Started;
        }
        client_->report(session_, state, position_ms);
        started_ = true;
    }

    void stop() override { client_->close(session_); }

private:
    std::shared_ptr<Client> client_;
    LiveSession session_;
    bool started_ = false;
};

}  // namespace

Backend::Backend(std::shared_ptr<Client> client) : client_(std::move(client)) {}

std::vector<GuideChannelInfo> Backend::channels() const
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!channels_.empty() && std::chrono::steady_clock::now() - channels_time_ < kChannelLifetime) {
            return channels_;
        }
    }
    // Send the request without the lock. Two threads can send it at the same time, and the last
    // result stays.
    auto result = client_->channels();
    std::lock_guard<std::mutex> lock(mutex_);
    channels_ = result;
    channels_time_ = std::chrono::steady_clock::now();
    return result;
}

std::vector<GuideChannel> Backend::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    auto all = channels();
    std::map<std::string, std::string> numbers;
    for (const auto& channel : all) {
        numbers[channel.id] = channel.number;
    }
    auto programs = client_->programs(start_unix_seconds, duration_seconds, numbers);
    std::vector<GuideChannel> result;
    result.reserve(all.size());
    for (auto& channel : all) {
        GuideChannel entry;
        entry.channel = std::move(channel);
        auto found = programs.find(entry.channel.id);
        if (found != programs.end()) {
            entry.airings = std::move(found->second);
        }
        result.push_back(std::move(entry));
    }
    return result;
}

std::unique_ptr<twinlead::LiveStream> Backend::open_channel(const GuideChannelInfo& channel) const
{
    return std::make_unique<JellyfinStream>(client_, client_->open(channel.id));
}

}  // namespace twinlead::jellyfin
