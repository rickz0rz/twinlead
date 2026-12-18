// A client for the HTTP API of a Channels DVR server. The default port of the server is 8089.
//
// All methods block until the response is complete. Call them on a background thread, for
// example with brls::async, and then show the result on the UI thread with brls::sync.

#pragma once

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "twinlead/http.hpp"
#include "twinlead/models.hpp"
#include "twinlead/channelsdvr/parse.hpp"

namespace twinlead::channelsdvr {

enum class StreamFormat {
    // The original MPEG transport stream, with no transcode. Recordings support HTTP range
    // requests, so a player can seek.
    MpegTs,
    // An HLS master playlist. The server transcodes to H.264 and AAC, except for the first
    // variant, which copies the video.
    Hls,
};

class Client {
public:
    // The device name that tells the server to select a tuner.
    static constexpr const char* kAnyDevice = "ANY";

    // base_url is the server root, for example "http://192.0.2.10:8089".
    explicit Client(std::string base_url, std::shared_ptr<HttpTransport> transport = std::make_shared<CurlTransport>());

    const std::string& base_url() const { return base_url_; }

    ServerStatus server_status() const;
    DvrStatus dvr_status() const;

    // All channels of all sources. The list includes hidden channels.
    std::vector<Channel> channels() const;

    // The guide for all channels, for the airings that overlap the time window.
    // The server cannot filter by channel, so ask for small windows (1 to 3 hours).
    std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const;

    // The airing that is on now for each channel.
    std::vector<GuideChannel> guide_now() const;

    std::vector<Show> shows() const;
    Show show(const std::string& show_id) const;
    // The recorded episodes of a show, from the newest to the oldest.
    std::vector<Episode> show_episodes(const std::string& show_id) const;
    std::vector<Episode> episodes() const;
    Episode episode(const std::string& episode_id) const;

    std::vector<RecordingJob> recording_jobs() const;

    // Requests that change the server. The file identifier is the same as Episode::id.
    // Saves the resume position of a recording, in whole seconds.
    void set_playback_time(const std::string& file_id, int seconds) const;
    // Marks a recording as watched or as not watched.
    void set_watched(const std::string& file_id, bool watched) const;
    // Moves a recording to the trash of the server. The web UI of the server can restore it.
    void delete_recording(const std::string& file_id) const;

    // Schedules a recording of one airing of the guide, without padding. The request body has
    // the airing as the server sends it in the guide, so the client first gets the guide for the
    // start time of the airing. Returns the new job.
    // Records the airing with the default padding of the server, as the web UI does.
    RecordingJob schedule_recording(const Airing& airing) const;
    // GET /dvr: the default padding and the disk of the recordings.
    RecordingSettings recording_settings() const;
    // Deletes a recording job. When the recording has started, the server stops it.
    void cancel_recording(const std::string& job_id) const;
    // Skips a job of a recording rule (pass), or records it again. The pass stays. Returns the
    // changed job.
    RecordingJob set_job_skipped(const std::string& job_id, bool skipped) const;

    std::vector<RecordingRule> recording_rules() const;
    // Makes a pass for the series of the airing (Airing::series_id). The server then schedules
    // the airings of the series. new_only limits the pass to new episodes. Returns the rule.
    RecordingRule create_series_pass(const Airing& airing, bool new_only) const;
    // Deletes a rule. The server also deletes the jobs of the rule that have not started.
    void delete_rule(const std::string& rule_id) const;

    // Makes a channel a favorite, or makes it not a favorite. The server changes the value of
    // the channel of one source: use GuideChannelInfo::device_id and number. Returns the new value.
    bool toggle_favorite(const std::string& device_id, const std::string& number) const;

    // The guide search of the web UI. guide_search_groups() gives the shows that match the text,
    // and group_airings() gives the airings of one show. Many shows have no airings.
    std::vector<GuideSearchGroup> guide_search_groups(const std::string& text) const;
    std::vector<GroupAiring> group_airings(const std::string& group_id) const;

    // The channel collections that people made in the web UI of the server.
    std::vector<ChannelCollection> channel_collections() const;
    // Adds a channel to a channel collection, or removes it from the collection. channel_id is
    // GuideChannelInfo::id. Returns the changed collection.
    ChannelCollection set_collection_channel(const std::string& slug, const std::string& channel_id,
                                             bool include) const;

    // Stream URIs. These methods send no request.
    // The server tunes a tuner when the player opens a channel URI.
    std::string channel_stream_url(const std::string& channel_number, StreamFormat format = StreamFormat::MpegTs,
                                   const std::string& device = kAnyDevice) const;
    // The file identifier is the same as Episode::id. Open the HLS playlist only to play it:
    // the server shows a "Watching" activity when a client reads it.
    std::string recording_stream_url(const std::string& file_id, StreamFormat format = StreamFormat::MpegTs) const;

    // The format that the app plays: the "Stream Format" setting. The Backend uses it for live TV and
    // recordings. Another thread can change it.
    StreamFormat stream_format() const { return stream_format_.load(); }
    void set_stream_format(StreamFormat format) { stream_format_.store(format); }


private:
    std::string get(const std::string& path) const;
    std::string send(const std::string& method, const std::string& path, const std::string& body = "") const;

    std::string base_url_;
    std::shared_ptr<HttpTransport> transport_;
    std::atomic<StreamFormat> stream_format_{StreamFormat::MpegTs};
};

}  // namespace twinlead::channelsdvr
