// The interface between the app and one server. Each server type has its own implementation,
// for example twinlead::channelsdvr::Backend and twinlead::plex::Backend.
//
// The interface has the guide and live TV. The other features (recordings, the recording
// schedule, favorites and channel collections) are only in Channels DVR now. The app gets them
// from channels_dvr(). Refer to docs/design/server-backends.md.
//
// All methods block until the responses are complete. Call them on a background thread.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "twinlead/http.hpp"
#include "twinlead/models.hpp"

namespace twinlead {

namespace channelsdvr {
class Client;
}

// A live channel that the player opens. For some server types, the server keeps a tuner for the
// stream until stop().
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

    // Opens a live channel of the guide. For some server types, this tunes a tuner. Throws an
    // exception when the server cannot open the channel.
    virtual std::unique_ptr<LiveStream> open_channel(const GuideChannelInfo& channel) const = 0;

    // The Channels DVR client, for the features that only Channels DVR has in the app now.
    // Null for the other server types.
    virtual std::shared_ptr<channelsdvr::Client> channels_dvr() const { return nullptr; }
};

}  // namespace twinlead
