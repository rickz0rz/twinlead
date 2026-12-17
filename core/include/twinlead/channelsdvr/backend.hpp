// The Backend for a Channels DVR server. It sends the requests of twinlead::channelsdvr::Client.

#pragma once

#include <memory>

#include "twinlead/backend.hpp"
#include "twinlead/channelsdvr/client.hpp"

namespace twinlead::channelsdvr {

class Backend : public twinlead::Backend {
public:
    explicit Backend(std::shared_ptr<Client> client);

    std::string server_type() const override { return "channels"; }
    std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const override;
    std::vector<ChannelCollection> channel_collections() const override;
    // Sends no request. The server tunes a tuner when the player opens the URL.
    std::unique_ptr<LiveStream> open_channel(const GuideChannelInfo& channel) const override;
    std::shared_ptr<twinlead::Recordings> recordings() const override { return recordings_; }
    std::vector<RecordingJob> scheduled_recordings() const override { return client_->recording_jobs(); }
    bool can_record() const override { return true; }
    RecordingJob record_airing(const Airing& airing, const GuideChannelInfo& channel) const override
    {
        (void)channel;
        return client_->schedule_recording(airing);
    }
    void cancel_recording(const RecordingJob& job) const override { client_->cancel_recording(job.id); }
    std::shared_ptr<Client> channels_dvr() const override { return client_; }

private:
    std::shared_ptr<Client> client_;
    std::shared_ptr<twinlead::Recordings> recordings_;
};

}  // namespace twinlead::channelsdvr
