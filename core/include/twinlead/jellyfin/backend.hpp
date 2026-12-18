// The Backend for a Jellyfin server with Live TV. It sends the requests of
// twinlead::jellyfin::Client.
//
// GuideChannelInfo::id is the item identifier of the channel, and open_channel() opens the
// channel on a tuner of the server.

#pragma once

#include <chrono>
#include <memory>
#include <mutex>

#include "twinlead/backend.hpp"
#include "twinlead/jellyfin/client.hpp"

namespace twinlead::jellyfin {

class Backend : public twinlead::Backend {
public:
    explicit Backend(std::shared_ptr<Client> client);

    std::string server_type() const override { return "jellyfin"; }

    // The programs of the guide that have the text in their name, on the channels of the guide.
    std::vector<GuideSearchResult> search_guide(const std::string& text) const override;

    // "Transcoded": the server converts live TV and recordings to H.264 and AAC.
    void set_transcode(bool transcode) override { client_->set_transcode(transcode); }

    // The guide has each channel of the user, also a channel with no airing in the window.
    std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const override;

    // Opens the channel. The stream keeps the tuner until LiveStream::stop(). Throws TuneError
    // when no tuner is free.
    std::unique_ptr<twinlead::LiveStream> open_channel(const GuideChannelInfo& channel) const override;

    // The recordings of the user. Delete needs a user that can delete content.
    std::shared_ptr<twinlead::Recordings> recordings() const override { return recordings_; }

    std::optional<LiveFeed> live_feed() const override { return client_->live_feed(); }

    // A favorite is user data of the channel. Each user has different favorites.
    bool can_favorite() const override { return true; }

    RecordingSettings recording_settings() const override { return client_->recording_settings(); }
    bool set_favorite(const GuideChannelInfo& channel, bool favorite) const override;

    // The timers of the server, with the channel numbers of the guide.
    std::vector<RecordingJob> scheduled_recordings() const override;

    bool can_record() const override { return true; }
    // Returns the new timer, from the scheduled recordings.
    RecordingJob record_airing(const Airing& airing, const GuideChannelInfo& channel) const override;
    // Cancels the timer of the job.
    void cancel_recording(const RecordingJob& job) const override;
    // A series recording is a series timer. A program of a series has the "Series" category.
    bool can_record_series(const Airing& airing) const override;
    std::optional<RecordingRule> series_recording(const Airing& airing) const override;
    RecordingRule record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const override;
    void cancel_series(const RecordingRule& rule) const override;
    // Skip cancels the timer of the airing. The server keeps it as "Cancelled".
    bool can_skip() const override { return true; }
    RecordingJob set_skipped(const RecordingJob& job, bool skip) const override;

private:
    // The backend keeps the channels for some minutes, because the guide asks for them each time
    // it gets more hours.
    std::vector<GuideChannelInfo> channels() const;

    std::shared_ptr<Client> client_;
    std::shared_ptr<twinlead::Recordings> recordings_;
    mutable std::mutex mutex_;
    mutable std::vector<GuideChannelInfo> channels_;
    mutable std::chrono::steady_clock::time_point channels_time_;
};

}  // namespace twinlead::jellyfin
