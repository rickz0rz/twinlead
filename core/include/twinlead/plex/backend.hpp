// The Backend for a Plex Media Server with Live TV. It sends the requests of
// twinlead::plex::Client.
//
// The guide has the channels of all DVRs of the server. GuideChannelInfo::device_id is the key of
// the DVR of the channel, and open_channel() tunes a tuner of that DVR.

#pragma once

#include <chrono>
#include <memory>
#include <mutex>

#include "twinlead/backend.hpp"
#include "twinlead/plex/client.hpp"

namespace twinlead::plex {

class Backend : public twinlead::Backend {
public:
    explicit Backend(std::shared_ptr<Client> client);

    std::string server_type() const override { return "plex"; }

    // The guide has each channel of the lineup, also a channel with no airing in the window.
    std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const override;

    // Tunes the channel. The stream keeps the tuner until LiveStream::stop(), or until the
    // player stops to read the stream for some minutes. Throws TuneError when no tuner is free.
    std::unique_ptr<twinlead::LiveStream> open_channel(const GuideChannelInfo& channel) const override;

private:
    struct Lineup {
        Dvr dvr;
        std::vector<GuideChannelInfo> channels;
    };

    // The DVRs and their channels. The backend keeps them for some minutes, because the guide
    // asks for them each time it gets more hours.
    std::vector<Lineup> lineups() const;

    std::shared_ptr<Client> client_;
    mutable std::mutex mutex_;
    mutable std::vector<Lineup> lineups_;
    mutable std::chrono::steady_clock::time_point lineups_time_;
};

}  // namespace twinlead::plex
