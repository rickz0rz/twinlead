// The Backend for a Plex Media Server with Live TV. It sends the requests of
// twinlead::plex::Client.
//
// The guide has the channels of all DVRs of the server. GuideChannelInfo::device_id is the key of
// the DVR of the channel, and open_channel() tunes a tuner of that DVR.

#pragma once

#include <map>
#include <chrono>
#include <memory>
#include <mutex>

#include "twinlead/backend.hpp"
#include "twinlead/plex/client.hpp"

namespace twinlead::plex {

// Removes the zeros at the start of a channel number, for example "002" to "2" and "004.1" to
// "4.1". A number that is only zeros keeps one zero. Other text does not change.
std::string strip_leading_zeros(const std::string& number);

struct BackendOptions {
    // Plex lineups can have numbers such as "002". When true, the guide shows "2".
    bool strip_leading_zeros = true;
};

class Backend : public twinlead::Backend {
public:
    explicit Backend(std::shared_ptr<Client> client, BackendOptions options = {});

    std::string server_type() const override { return "plex"; }

    // "Transcoded": the server converts live TV and recordings to H.264 and AAC.
    void set_transcode(bool transcode) override { client_->set_transcode(transcode); }

    // The guide has each channel of the lineup, also a channel with no airing in the window.
    std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const override;

    // The episodes and movies of the guide search, on the channels of the lineups.
    std::vector<GuideSearchResult> search_guide(const std::string& text) const override;

    // Tunes the channel. The stream keeps the tuner until LiveStream::stop(), or until the
    // player stops to read the stream for some minutes. Throws TuneError when no tuner is free.
    std::unique_ptr<twinlead::LiveStream> open_channel(const GuideChannelInfo& channel) const override;

    // The DVR recordings in the TV show and movie libraries. Delete needs the server setting
    // "Allow media deletion".
    std::shared_ptr<twinlead::Recordings> recordings() const override { return recordings_; }

    std::optional<LiveFeed> live_feed() const override { return client_->live_feed(); }

    // The scheduled recordings of the DVR. The airing of a job has the channel number that the
    // guide shows.
    std::vector<RecordingJob> scheduled_recordings() const override;

    bool can_record() const override { return true; }
    // Returns the job of the new subscription, from the scheduled recordings.
    RecordingJob record_airing(const Airing& airing, const GuideChannelInfo& channel) const override;
    // Deletes the subscription of the job.
    void cancel_recording(const RecordingJob& job) const override;
    // A series recording is the "All Episodes" subscription of the show. Plex cannot skip one
    // airing of a show subscription.
    bool can_record_series(const Airing& airing) const override { return !airing.series_id.empty(); }
    std::optional<RecordingRule> series_recording(const Airing& airing) const override;
    RecordingRule record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const override;
    void cancel_series(const RecordingRule& rule) const override;

    // plex.tv keeps the favorite channels of the account. A change sends the full list again,
    // with the favorites of other servers.
    bool can_favorite() const override { return true; }

    // The padding of the first DVR. Plex gives no free space.
    RecordingSettings recording_settings() const override;
    bool set_favorite(const GuideChannelInfo& channel, bool favorite) const override;

private:
    struct Lineup {
        Dvr dvr;
        std::vector<GuideChannelInfo> channels;
        // The channel numbers as the server sends them, before strip_leading_zeros.
        std::map<std::string, std::string> server_numbers;
    };

    // The identifier of the server. The backend gets it one time.
    std::string machine_identifier() const;

    // The DVRs and their channels. The backend keeps them for some minutes, because the guide
    // asks for them each time it gets more hours.
    std::vector<Lineup> lineups() const;

    std::shared_ptr<Client> client_;
    BackendOptions options_;
    std::shared_ptr<twinlead::Recordings> recordings_;
    mutable std::mutex mutex_;
    mutable std::vector<Lineup> lineups_;
    mutable std::chrono::steady_clock::time_point lineups_time_;
    mutable std::string machine_identifier_;
};

}  // namespace twinlead::plex
