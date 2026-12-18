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

    // "Transcoded" is the HLS stream of the server.
    void set_transcode(bool transcode) override
    {
        client_->set_stream_format(transcode ? StreamFormat::Hls : StreamFormat::MpegTs);
    }
    std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const override;
    std::vector<ChannelCollection> channel_collections() const override;
    // Gets the airings of the first shows that the guide search finds, 4 shows at a time. A show
    // that answers with an error is skipped. The channel of an airing is the first of its
    // channels that the guide has and does not hide.
    std::vector<GuideSearchResult> search_guide(const std::string& text) const override;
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
    // A series recording is a Series Pass.
    bool can_record_series(const Airing& airing) const override { return !airing.series_id.empty(); }
    std::optional<RecordingRule> series_recording(const Airing& airing) const override
    {
        for (auto& rule : client_->recording_rules()) {
            if (!airing.series_id.empty() && rule.series_id == airing.series_id) {
                return rule;
            }
        }
        return std::nullopt;
    }
    RecordingRule record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const override
    {
        (void)channel;
        return client_->create_series_pass(airing, new_only);
    }
    void cancel_series(const RecordingRule& rule) const override { client_->delete_rule(rule.id); }
    bool can_skip() const override { return true; }
    RecordingJob set_skipped(const RecordingJob& job, bool skip) const override
    {
        return client_->set_job_skipped(job.id, skip);
    }
    std::shared_ptr<Client> channels_dvr() const override { return client_; }

    // The server only toggles a favorite. Toggle again when the result is not the value that
    // the app asked for, for example after a change in another app.
    bool can_favorite() const override { return true; }
    bool set_favorite(const GuideChannelInfo& channel, bool favorite) const override
    {
        bool now = client_->toggle_favorite(channel.device_id, channel.number);
        if (now != favorite) {
            now = client_->toggle_favorite(channel.device_id, channel.number);
        }
        return now;
    }

    RecordingSettings recording_settings() const override { return client_->recording_settings(); }

    // The event stream of the server.
    std::optional<LiveFeed> live_feed() const override
    {
        return LiveFeed{LiveServer::ChannelsDvr, client_->base_url() + "/dvr/events/subscribe", {}, ""};
    }

private:
    std::shared_ptr<Client> client_;
    std::shared_ptr<twinlead::Recordings> recordings_;
};

}  // namespace twinlead::channelsdvr
