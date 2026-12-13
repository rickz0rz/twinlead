#include "twinlead/plex/backend.hpp"

#include <map>

namespace twinlead::plex {
namespace {

// The time that the backend keeps the DVRs and their channels.
constexpr auto kLineupLifetime = std::chrono::minutes(30);

// A live stream on a Plex server. The server keeps the tuner for the session.
class PlexStream : public twinlead::LiveStream {
public:
    PlexStream(std::shared_ptr<Client> client, LiveSession session)
        : twinlead::LiveStream(client->live_stream(session)), client_(std::move(client)), session_(std::move(session))
    {
    }

    bool needs_reports() const override { return true; }

    void report(bool paused, int64_t position_ms) override
    {
        client_->timeline(session_, paused ? PlayState::Paused : PlayState::Playing, position_ms);
    }

    void stop() override
    {
        // Without the stopped state, the server shows the session as playing until its time limit.
        try {
            client_->timeline(session_, PlayState::Stopped, 0);
        } catch (const std::exception&) {
            // The stop requests below end the session also.
        }
        client_->stop(session_);
    }

private:
    std::shared_ptr<Client> client_;
    LiveSession session_;
};

}  // namespace

Backend::Backend(std::shared_ptr<Client> client) : client_(std::move(client)) {}

std::vector<Backend::Lineup> Backend::lineups() const
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!lineups_.empty() && std::chrono::steady_clock::now() - lineups_time_ < kLineupLifetime) {
            return lineups_;
        }
    }
    // Send the requests without the lock. Two threads can send them at the same time, and the
    // last result stays.
    std::vector<Lineup> result;
    for (auto& dvr : client_->dvrs()) {
        if (dvr.epg_identifier.empty()) {
            continue;
        }
        Lineup lineup;
        lineup.channels = client_->channels(dvr);
        lineup.dvr = std::move(dvr);
        result.push_back(std::move(lineup));
    }
    std::lock_guard<std::mutex> lock(mutex_);
    lineups_ = result;
    lineups_time_ = std::chrono::steady_clock::now();
    return result;
}

std::vector<GuideChannel> Backend::guide(int64_t start_unix_seconds, int duration_seconds) const
{
    std::vector<GuideChannel> result;
    for (const auto& lineup : lineups()) {
        std::map<std::string, std::vector<Airing>> airings;
        for (auto& channel : client_->guide(lineup.dvr, start_unix_seconds, duration_seconds)) {
            airings[channel.channel.id] = std::move(channel.airings);
        }
        for (const auto& channel : lineup.channels) {
            GuideChannel entry;
            entry.channel = channel;
            auto found = airings.find(channel.id);
            if (found != airings.end()) {
                entry.airings = std::move(found->second);
            }
            result.push_back(std::move(entry));
        }
    }
    return result;
}

std::unique_ptr<twinlead::LiveStream> Backend::open_channel(const GuideChannelInfo& channel) const
{
    for (const auto& lineup : lineups()) {
        if (lineup.dvr.key == channel.device_id) {
            auto session = client_->tune(lineup.dvr, channel.id, new_identifier());
            return std::make_unique<PlexStream>(client_, std::move(session));
        }
    }
    throw TuneError("The server has no DVR " + channel.device_id);
}

}  // namespace twinlead::plex
