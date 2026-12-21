// The interface between the app and one server. Each server type has its own implementation,
// for example twinlead::channelsdvr::Backend and twinlead::plex::Backend.
//
// The interface has the guide, live TV and the recordings. The other features (the recording
// schedule, favorites and channel collections) are only in Channels DVR now. The app gets them
// from channels_dvr(). Refer to docs/design/server-backends.md.
//
// All methods block until the responses are complete. Call them on a background thread.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twinlead/http.hpp"
#include "twinlead/models.hpp"

namespace twinlead {

namespace channelsdvr {
class Client;
}

// The format of a stream. With Transcoded, the server converts live TV or a recording to H.264 and
// AAC ("Transcoded" in the settings). With Original, the player gets the stream as the server has it.
// The app gives the format to each open request.
enum class StreamFormat { Original, Transcoded };

// A stream that the player opens: a live channel, or a recording that the server converts. For some
// server types, the server keeps a tuner or a conversion for the stream until stop().
class LiveStream {
public:
    explicit LiveStream(StreamRequest request) : request_(std::move(request)) {}
    virtual ~LiveStream() = default;

    const StreamRequest& request() const { return request_; }

    // True when the server must get report() each 10 seconds while the player plays.
    virtual bool needs_reports() const { return false; }
    // Tells the server the state of the player. position_ms is the time that the player has
    // played.
    virtual void report(bool paused, int64_t position_ms)
    {
        (void)paused;
        (void)position_ms;
    }
    // Stops the stream on the server. Call it one time, when the player closes the stream.
    virtual void stop() {}

private:
    StreamRequest request_;
};

// The recorded shows and their episodes. Episode::show_id is the Show::id of the episode.
struct RecordingList {
    std::vector<Show> shows;
    std::vector<Episode> episodes;
};

// The recordings of a server: the list, the streams and the watch state.
class Recordings {
public:
    virtual ~Recordings() = default;

    virtual RecordingList list() const = 0;

    // The stream of a recording, with the HTTP headers that the server needs. Sends no request.
    virtual StreamRequest stream(const Episode& episode) const = 0;

    // Starts the stream of a recording in the format. Call stop() on the result when the player
    // closes it: a server that converts the recording keeps the conversion until then. Can send a
    // request. The default gives stream() in both formats, for a server that cannot convert.
    virtual std::unique_ptr<LiveStream> open(const Episode& episode, StreamFormat format) const
    {
        (void)format;
        return std::make_unique<LiveStream>(stream(episode));
    }

    // Saves the resume position of a recording. duration_seconds is the length of the recording.
    virtual void set_position(const std::string& episode_id, int seconds, int duration_seconds) const = 0;

    // Marks a recording as watched or unwatched. Unwatched also sets the position to the start.
    virtual void set_watched(const std::string& episode_id, bool watched) const = 0;

    // True when the player must call commercial_breaks(), because the list has no breaks.
    virtual bool loads_commercials() const { return false; }

    // The commercial breaks of a recording, as start and end pairs in seconds. Can send a request.
    // Returns an empty list when the server has no breaks for the recording.
    virtual std::vector<std::pair<double, double>> commercial_breaks(const Episode& episode) const
    {
        return episode.commercial_breaks();
    }

    // True when delete_recording() is available.
    virtual bool can_delete() const { return false; }

    // Deletes a recording. Throws std::logic_error when can_delete() is false.
    virtual void delete_recording(const std::string& episode_id) const;
};

enum class LiveServer { ChannelsDvr, Jellyfin, Plex };

// The connection for the live updates of a server.
struct LiveFeed {
    LiveServer server = LiveServer::ChannelsDvr;
    // An http or https URL. A WebSocket uses the same URL with the WebSocket upgrade.
    std::string url;
    // More header lines, for example the token. Never write them to the log.
    std::vector<std::string> headers;
    // A text message that the app sends every 30 seconds, so that the server keeps the
    // connection. Empty for none.
    std::string keep_alive;
};


class Backend {
public:
    virtual ~Backend() = default;

    // The server type, as the configuration file keeps it: "channels" or "plex".
    virtual std::string server_type() const = 0;

    // The guide for all channels, for the airings that overlap the time window. A channel that
    // the server cannot tune is hidden.
    virtual std::vector<GuideChannel> guide(int64_t start_unix_seconds, int duration_seconds) const = 0;

    // The channel collections of the server. The default is an empty list.
    virtual std::vector<ChannelCollection> channel_collections() const { return {}; }

    // True when the server can convert live TV and recordings: StreamFormat::Transcoded. The
    // default is false.
    virtual bool can_transcode() const { return false; }

    // Opens a live channel of the guide in the format. For some server types, this tunes a tuner.
    // Throws an exception when the server cannot open the channel.
    virtual std::unique_ptr<LiveStream> open_channel(const GuideChannelInfo& channel, StreamFormat format) const = 0;

    // Searches the guide for airings with the text in their title. Gives only the channels of the
    // guide that are not hidden, one airing for each title, episode title and start time, no
    // airings that ended, the soonest first. Sends requests to the server. The default is an
    // empty list.
    virtual std::vector<GuideSearchResult> search_guide(const std::string& text) const
    {
        (void)text;
        return {};
    }

    // The recordings of the server. Null when the app cannot show the recordings of the server.
    virtual std::shared_ptr<Recordings> recordings() const { return nullptr; }

    // The recordings that the server will make, and the recordings that it makes now. Each job
    // has its airing. The default is an empty list.
    virtual std::vector<RecordingJob> scheduled_recordings() const { return {}; }

    // True when record_airing() and cancel_recording() are available.
    virtual bool can_record() const { return false; }

    // Schedules a recording of one airing on the channel, and returns its job. Throws
    // std::logic_error when can_record() is false.
    virtual RecordingJob record_airing(const Airing& airing, const GuideChannelInfo& channel) const;

    // Cancels a scheduled recording, or stops a recording that has started. The job must not be
    // part of a series (RecordingJob::rule_id is empty). Throws std::logic_error when
    // can_record() is false.
    virtual void cancel_recording(const RecordingJob& job) const;

    // True when the server can record all episodes of the series of the airing, with
    // record_series(). The default is false.
    virtual bool can_record_series(const Airing& airing) const
    {
        (void)airing;
        return false;
    }

    // The series recording that records the series of the airing, or nothing. The default is
    // nothing.
    virtual std::optional<RecordingRule> series_recording(const Airing& airing) const
    {
        (void)airing;
        return std::nullopt;
    }

    // Records all episodes of the series of the airing, or only the new episodes. Returns the
    // series recording. Throws std::logic_error when can_record_series() is false.
    virtual RecordingRule record_series(const Airing& airing, const GuideChannelInfo& channel, bool new_only) const;

    // Cancels a series recording, with its scheduled recordings. Throws std::logic_error when
    // the server type has no series recordings.
    virtual void cancel_series(const RecordingRule& rule) const;

    // True when set_skipped() is available: the server can skip one airing of a series.
    virtual bool can_skip() const { return false; }

    // Skips one airing of a series, or records it again. Returns the changed job. Throws
    // std::logic_error when can_skip() is false.
    virtual RecordingJob set_skipped(const RecordingJob& job, bool skip) const;

    // The Channels DVR client, for the features that only Channels DVR has in the app now.
    // Null for the other server types.
    virtual std::shared_ptr<channelsdvr::Client> channels_dvr() const { return nullptr; }

    // The default padding and the free space of the server, for the settings. A value that the
    // server does not give, or that the user cannot read, is empty. Throws when the server does
    // not answer.
    virtual RecordingSettings recording_settings() const { return {}; }

    // True when the app can change the favorite channels of the server.
    virtual bool can_favorite() const { return false; }
    // Makes the channel a favorite when favorite is true, else removes it from the favorites.
    // Returns the value that the server keeps. Throws std::logic_error when can_favorite() is
    // false.
    virtual bool set_favorite(const GuideChannelInfo& channel, bool favorite) const;

    // The connection for the live updates of the server (live_updates.hpp), or nothing.
    virtual std::optional<LiveFeed> live_feed() const { return std::nullopt; }
};

}  // namespace twinlead
