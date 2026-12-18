// A client for Plex: the plex.tv account API and the Live TV API of a Plex Media Server.
// Refer to docs/design/plex-backend.md for the endpoints and the order of the requests.
//
// All methods block until the response is complete. Call them on a background thread.
//
// The token gives access to the Plex account. Do not write it to a log. The stream URL has the
// token in its query, so do not write that URL to a log either.

#pragma once

#include <atomic>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <optional>
#include <string>
#include <vector>

#include "twinlead/backend.hpp"
#include "twinlead/http.hpp"
#include "twinlead/models.hpp"

namespace twinlead::plex {

// The X-Plex-* values that identify the client to plex.tv and to the server.
struct ClientInfo {
    // A random value that stays the same for one installation. Use new_identifier() one time
    // and keep the value in the configuration.
    std::string identifier;
    std::string product = "twinlead";
    std::string version;
    std::string platform;     // For example "Nintendo Switch".
    std::string device_name;  // The name that the user sees in the list of devices of the account.
};

// Makes a random identifier in the UUID format (version 4).
std::string new_identifier();

// A sign-in code. The user types the code at kLinkUrl, then check_pin() gets the token.
struct Pin {
    int64_t id = 0;
    std::string code;        // Four characters, for example "AB12".
    std::string expires_at;  // An ISO 8601 time.
    std::string auth_token;  // Empty until the user enters the code.

    bool claimed() const { return !auth_token.empty(); }
};

struct Connection {
    std::string uri;  // For example "https://192-0-2-10.<hash>.plex.direct:32400".
    std::string address;
    int port = 0;
    std::string protocol;  // "http" or "https".
    bool local = false;    // True when the address is on the network of the server.
    bool relay = false;    // True for the slow relay of plex.tv. Use it only when no other URI works.
};

// A Plex Media Server of the account.
struct Server {
    std::string name;
    std::string machine_identifier;
    std::string version;
    // The token for requests to this server. It can be different from the account token, for
    // example for a server that a friend shares.
    std::string access_token;
    bool owned = false;
    std::vector<Connection> connections;
};

// The plex.tv account API.
class Account {
public:
    static constexpr const char* kLinkUrl = "https://plex.tv/link";

    explicit Account(ClientInfo client, std::shared_ptr<HttpTransport> transport = std::make_shared<CurlTransport>(),
                     std::string base_url = "https://plex.tv");

    // Makes a sign-in code. It expires after approximately 15 minutes.
    Pin create_pin() const;
    // Reads the code again. Pin::auth_token has the token after the user enters the code.
    // Send this request at most one time each second.
    Pin check_pin(int64_t pin_id) const;

    // Returns false when plex.tv refuses the token (status 401). Throws ApiError for other
    // statuses that are not a success, because then the token can still be correct.
    bool token_valid(const std::string& token) const;

    // The servers of the account and the servers that friends share with it. Other devices,
    // for example players, are not in the list.
    std::vector<Server> servers(const std::string& token) const;

private:
    HttpResponse request(const std::string& method, const std::string& path, const std::string& token) const;

    ClientInfo client_;
    std::shared_ptr<HttpTransport> transport_;
    std::string base_url_;
};

// A tuner device of a DVR, for example an HDHomeRun.
struct ChannelMapping {
    std::string channel_key;     // The key of the guide channel: GuideChannelInfo::id.
    std::string device_channel;  // The channel of the tuner, for example "2.1".
    bool enabled = false;
};

struct TunerDevice {
    std::string key;
    std::string make;
    std::string model;
    int tuners = 0;
    std::string status;  // For example "alive".
    std::vector<ChannelMapping> channels;
};

// GET /livetv/dvrs: a DVR is a guide lineup with one or more tuner devices.
struct Dvr {
    std::string key;
    std::string uuid;
    // The guide provider of the DVR, for example "tv.plex.providers.epg.cloud:3". The guide
    // requests use it as the first part of the path.
    std::string epg_identifier;
    std::string lineup_title;
    std::vector<TunerDevice> devices;
    // The default padding of a new recording, from the settings of the DVR.
    RecordingPadding padding;

    // True when an enabled mapping of a device has the channel.
    bool can_tune(const std::string& channel_key) const;
};

// A live TV session on the server. The server keeps the tuner until stop() or until no client
// reads the stream for some minutes.
struct LiveSession {
    std::string id;                // The session of the server: the path /livetv/sessions/<id>.
    std::string playback_session;  // The X-Plex-Session-Identifier that tune() sent.
    std::string grab_key;          // The path of the media grab operation. stop() deletes it.
    std::string key;               // The metadata key, for timeline().
    std::string rating_key;        // The rating key, for timeline().
    std::string video_codec;       // The codecs of the broadcast, for example "mpeg2video" and "ac3".
    std::string audio_codec;
};

// The server could not tune the channel, for example because no tuner is free.
class TuneError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class PlayState {
    Playing,
    Paused,
    Buffering,
    Stopped,
};

// GET /library/sections: a library of the server.
struct LibrarySection {
    std::string key;
    std::string type;  // For example "show" or "movie".
    std::string title;
};

// A favorite channel of the Plex account. plex.tv keeps the list, with the channels of each server
// and of the Plex channels.
struct FavoriteChannel {
    // "server://<machine identifier>/<epg identifier>" for a channel of a DVR.
    std::string source;
    // The channel key of the lineup, the same as GuideChannelInfo::id.
    std::string id;
    std::string title;
    std::string thumb;
    std::string vcn;
};

// The source of the favorite channels of a DVR.
std::string favorite_source(const std::string& machine_identifier, const Dvr& dvr);

// A client for one Plex Media Server.
class Client {
public:
    // base_url is a Connection::uri, for example "http://192.0.2.10:32400". token is the
    // Server::access_token.
    Client(std::string base_url, std::string token, ClientInfo client,
           std::shared_ptr<HttpTransport> transport = std::make_shared<CurlTransport>());

    const std::string& base_url() const { return base_url_; }

    // The notification WebSocket of the server.
    LiveFeed live_feed() const;

    // The name of the server.
    std::string friendly_name() const;
    // The identifier of the server, for example for the favorite channels.
    std::string machine_identifier() const;

    // The favorite channels of the account, from plex.tv. The token of the server is enough for
    // the owner of the server.
    std::vector<FavoriteChannel> favorite_channels() const;
    // Replaces the list on plex.tv. Send all entries, also the entries of other sources.
    void set_favorite_channels(const std::vector<FavoriteChannel>& channels) const;

    std::vector<Dvr> dvrs() const;

    // The channels of the guide lineup of the DVR. A channel that no tuner device has in an
    // enabled mapping is hidden. GuideChannelInfo::id is the key for tune(), and
    // GuideChannelInfo::device_id is the key of the DVR.
    std::vector<GuideChannelInfo> channels(const Dvr& dvr) const;

    // The guide for all channels, for the airings that overlap the time window. Ask for small
    // windows (1 to 3 hours): 3 hours for 350 channels is approximately 3.5 MB of JSON.
    // Channels with no airing in the window are not in the result.
    std::vector<GuideChannel> guide(const Dvr& dvr, int64_t start_unix_seconds, int duration_seconds) const;

    // The airings of the guide search (GET /<epg>/hubs/search). Reads the "episode" and the
    // "movie" hubs, with 100 items at most in each. The result has the shape of guide(): one
    // entry for each channel, with its airings. Do not stop the request before its end: the
    // server then answers the next search only after about 10 seconds.
    std::vector<GuideChannel> search_guide(const Dvr& dvr, const std::string& text) const;

    // Starts a live TV session on a tuner of the DVR. playback_session is a new identifier
    // (new_identifier()) for each time the user watches a channel. Throws TuneError when the
    // server cannot tune the channel.
    LiveSession tune(const Dvr& dvr, const std::string& channel_key, const std::string& playback_session) const;

    // The HLS URL of the session, for the player. The server copies the video and the audio of
    // the broadcast when the codecs are in the profile of the client: H.264, HEVC and MPEG-2
    // video, and AAC, AC-3, E-AC-3 and MP3 audio. This method sends no request.
    std::string live_stream_url(const LiveSession& session) const;

    // The same stream as live_stream_url(), but the token is in a header line and not in the
    // URL. The player can write this URL to the log.
    StreamRequest live_stream(const LiveSession& session) const;

    // Tells the server the state of the playback. Send it each 10 seconds while the player
    // plays, and when the state changes.
    void timeline(const LiveSession& session, PlayState state, int64_t time_ms) const;

    // Stops the session and frees the tuner.
    void stop(const LiveSession& session) const;

    // The airings that the DVR will record or records now (GET /media/subscriptions/scheduled).
    // RecordingJob::id is the key of the grab operation, rule_id is the subscription of the
    // show, and channel_id is the channel identifier of the guide. The client skips the
    // recordings that are complete.
    std::vector<RecordingJob> scheduled_recordings() const;

    // Records one airing, as "This Episode" in Plex Web. The client reads the subscription
    // template of the airing (Airing::program_id is its guid) and sends the one-time
    // subscription of the template with its default settings. Returns the subscription key.
    std::string record_airing(const Airing& airing) const;

    // Records all episodes of the show of the airing, as "All Episodes" in Plex Web. new_only
    // sets the "Airings" setting: "New Airings Only" or "New and Repeat Airings". Returns the
    // subscription key.
    std::string record_series(const Airing& airing, bool new_only) const;

    // The "All Episodes" subscription of a show (Airing::series_id is the guid of the show), or
    // nothing. RecordingRule::id is the subscription key.
    std::optional<RecordingRule> series_subscription(const std::string& show_guid) const;

    // Deletes a subscription, with its scheduled recordings.
    void delete_subscription(const std::string& subscription_key) const;

    std::vector<LibrarySection> library_sections() const;

    // Adds the DVR recordings of a "show" or "movie" section to the list. A recording is an item
    // with media from the DVR (origin "dvr"). The server cannot filter for this, so the client
    // reads all the items of the section in pages. The episodes of a TV show get the rating key
    // of the show as Episode::show_id. All the movies of a section get one Show, with the title
    // of the section.
    void add_recordings(const LibrarySection& section, RecordingList& list) const;

    // The URL of a server image (a "thumb" or "art" path), made smaller by the server. The URL
    // has no token: send the X-Plex-Token header. This method sends no request.
    std::string image_url(const std::string& path, int width, int height) const;

    // The stream of a media file (Episode::media_key). The token is in a header line.
    StreamRequest media_stream(const std::string& media_key) const;

    // With transcode, the server converts live TV and recordings to H.264 and AAC at 1080p and
    // 8 Mbit/s at most. Without it, the server copies the streams of the broadcast.
    void set_transcode(bool transcode) { *transcode_ = transcode; }
    bool transcode() const { return *transcode_; }

    // The HLS stream of a library item (rating_key), converted to H.264 and AAC. The playlist
    // has all the segments, so the player can seek. The client first sends the decision request
    // of the conversion. The token is in a header line. Stop the
    // conversion with stop_transcode() and the same playback_session.
    StreamRequest transcoded_stream(const std::string& rating_key, const std::string& playback_session) const;

    // The commercial markers of a library item (GET /library/metadata/<key>?includeMarkers=1),
    // as start and end pairs in seconds. The server makes them when "Detect commercials" is on
    // for the DVR.
    std::vector<std::pair<double, double>> commercial_markers(const std::string& rating_key) const;

    // Stops the conversion of a transcoded_stream().
    void stop_transcode(const std::string& playback_session) const;

    // Saves the resume position of a library item.
    void set_progress(const std::string& rating_key, int64_t time_ms) const;

    // Marks a library item as watched or unwatched.
    void set_watched(const std::string& rating_key, bool watched) const;

    // True when the server lets this account delete media files: the "Allow media deletion"
    // setting of the server is on.
    bool media_deletion_allowed() const;
    // Deletes a library item and its media files from the disk of the server. The server has no
    // trash for them.
    void delete_item(const std::string& rating_key) const;

private:
    std::vector<std::string> headers(const std::string& playback_session = "") const;
    std::string request(const std::string& method, const std::string& path_and_query,
                        const std::string& playback_session = "") const;
    std::string client_query(const std::string& playback_session, bool with_token = true) const;
    // Sends the subscription of the template of the airing: "All Episodes" when series is true,
    // else "This Episode".
    std::string subscribe(const Airing& airing, bool series, bool new_only) const;

    std::string base_url_;
    std::string token_;
    ClientInfo client_;
    std::shared_ptr<HttpTransport> transport_;
    // Shared by the copies of the client. The settings change it while a worker thread reads it.
    std::shared_ptr<std::atomic<bool>> transcode_ = std::make_shared<std::atomic<bool>>(false);
};

}  // namespace twinlead::plex
