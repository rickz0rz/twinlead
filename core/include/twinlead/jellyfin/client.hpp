// A client for the Live TV API of a Jellyfin server.
// Refer to docs/design/jellyfin-backend.md for the endpoints and the order of the requests.
//
// All methods block until the response is complete. Call them on a background thread.
//
// The token gives access to the Jellyfin account. Do not write it to a log. The client sends it
// only in the Authorization header, never in a URL.

#pragma once

#include <atomic>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twinlead/backend.hpp"
#include "twinlead/http.hpp"
#include "twinlead/models.hpp"

namespace twinlead::jellyfin {

// The values of the Authorization header that identify the client to the server.
struct ClientInfo {
    std::string client = "twinlead";
    // The name that the server shows in its list of devices, for example "Nintendo Switch".
    std::string device;
    // A random value that stays the same for one installation.
    std::string device_id;
    std::string version;
};

// GET /System/Info/Public. The server sends it without a token.
struct ServerInfo {
    std::string id;
    std::string name;
    std::string version;
    std::string product;  // "Jellyfin Server" for Jellyfin.

    bool is_jellyfin() const { return product == "Jellyfin Server"; }
};

// A Quick Connect request. The person enters the code in a signed-in Jellyfin app.
struct QuickConnect {
    std::string code;    // 6 digits.
    std::string secret;  // Do not show it and do not write it to a log.
};

// The result of a sign-in.
struct Session {
    std::string token;
    std::string user_id;
    std::string user_name;
};

// An open live stream. The server keeps the tuner until close().
struct LiveSession {
    std::string item_id;  // The channel.
    std::string media_source_id;
    std::string live_stream_id;
    std::string play_session_id;
    std::string video_codec;  // The codecs of the broadcast, for example "mpeg2video" and "ac3".
    std::string audio_codec;
    // The HLS path of a converted stream, without the token. Empty when the server sends the
    // original stream.
    std::string transcoding_url;
};

enum class PlayState {
    Started,
    Playing,
    Paused,
};

// The server could not open the channel, for example because no tuner is free.
class TuneError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Reads an ISO 8601 UTC time such as "2026-12-14T08:00:00.0000000Z". Returns 0 when the text is
// not in that format.
int64_t parse_utc_time(const std::string& text);

class Client {
public:
    // base_url is for example "http://192.0.2.10:8096". token and user_id are empty before the
    // sign-in.
    Client(std::string base_url, ClientInfo client, std::string token = "", std::string user_id = "",
           std::shared_ptr<HttpTransport> transport = std::make_shared<CurlTransport>());

    const std::string& base_url() const { return base_url_; }

    // The padding of /LiveTv/Timers/Defaults, and the free space of the recordings folder from
    // /System/Info/Storage. Only an administrator can read the free space.
    RecordingSettings recording_settings() const;

    // Makes the item a favorite of the user, or removes it from the favorites. Returns the value
    // that the server keeps.
    bool set_favorite(const std::string& item_id, bool favorite) const;

    // The WebSocket of the server, with the Authorization header of the client.
    LiveFeed live_feed() const;

    // The requests before the sign-in. They need no token.
    ServerInfo public_info() const;
    bool quick_connect_enabled() const;
    QuickConnect initiate_quick_connect() const;
    // True after the person enters the code. Send this request at most one time each second.
    bool quick_connect_ready(const std::string& secret) const;
    Session authenticate_quick_connect(const std::string& secret) const;
    // Throws ApiError with status 401 when the name or the password is not correct.
    Session authenticate(const std::string& user_name, const std::string& password) const;

    // True when live TV is on for the server and the user.
    bool live_tv_enabled() const;
    // The channels of the user. GuideChannelInfo::id is the item identifier of the channel.
    std::vector<GuideChannelInfo> channels() const;
    // The programs that overlap the time window, for each channel identifier. The airings have
    // the channel numbers of the channels in the map.
    std::map<std::string, std::vector<Airing>> programs(int64_t start_unix_seconds, int duration_seconds,
                                                        const std::map<std::string, std::string>& numbers) const;

    // The recordings that the server will make or makes now (GET /LiveTv/Timers). RecordingJob::id
    // is the timer identifier, rule_id is the series timer and channel_id is the channel item.
    // The airings have the channel numbers of the channels in the map. The client skips the
    // timers that are complete.
    std::vector<RecordingJob> timers(const std::map<std::string, std::string>& numbers) const;

    // Records one program (Airing::program_id), with the default settings of the server.
    void record_program(const std::string& program_id) const;
    // Cancels a timer. For a timer that records now, the server stops the recording.
    void cancel_timer(const std::string& timer_id) const;

    // Records the series of a program, as "Record series" in the web client. The client sends
    // the default settings of the program, with RecordNewOnly set to new_only.
    void record_series(const std::string& program_id, bool new_only) const;
    // The series timer that records the program, or nothing. RecordingRule::id is the series
    // timer identifier.
    std::optional<RecordingRule> series_timer(const std::string& program_id) const;
    // Cancels a series timer, with its scheduled recordings.
    void cancel_series_timer(const std::string& series_timer_id) const;

    // With transcode, the server converts live TV and recordings to H.264 and AAC at 8 Mbit/s at
    // most. Without it, the server sends the original stream.
    void set_transcode(bool transcode) { *transcode_ = transcode; }
    bool transcode() const { return *transcode_; }

    // The programs with the text in their name (GET /Items with searchTerm), 100 at most, as
    // airings with the identifier of their channel. Airing::channel is empty. The server ignores
    // the date filters, so the result can have programs that ended.
    std::vector<std::pair<std::string, Airing>> search_programs(const std::string& text) const;

    // Opens the channel on a tuner. Throws TuneError when the server cannot open it.
    LiveSession open(const std::string& channel_id) const;
    // Starts the converted stream of a recording (Episode::id). Use live_stream() for the URL and
    // close() to stop the conversion.
    LiveSession open_recording(const Episode& episode) const;
    // The stream of the session, with the token in a header line: MPEG-TS, or HLS when the server
    // converts the stream. This method sends no request.
    StreamRequest live_stream(const LiveSession& session) const;
    // Tells the server the state of the playback. Send Started one time, then Playing or Paused
    // each 10 seconds.
    void report(const LiveSession& session, PlayState state, int64_t position_ms) const;
    // Stops the playback session and closes the live stream, so the tuner becomes free. For a
    // converted stream, it also stops the conversion.
    void close(const LiveSession& session) const;

    // The recordings of the user. The episodes of a series get the series identifier as
    // Episode::show_id. Each movie and each program without a series gets a Show of its own.
    // Episode::media_key is the media source identifier.
    // can_delete, when it is not null, becomes true when the user can delete the recordings
    // (CanDelete). The client then gets the first complete recording again, because the list
    // does not have CanDelete.
    RecordingList recordings(bool* can_delete = nullptr) const;
    // The file of a recording, with the token in a header line. This method sends no request.
    StreamRequest recording_stream(const Episode& episode) const;
    // The commercial segments of an item (GET /MediaSegments/<id>), as start and end pairs in
    // seconds. A media segment provider plugin makes them. Without one, the list is empty.
    std::vector<std::pair<double, double>> commercial_segments(const std::string& item_id) const;
    // Saves the resume position of an item for the user.
    void set_position(const std::string& item_id, int64_t position_ms) const;
    // Marks an item as played or not played for the user. "Played" also removes the position.
    void set_played(const std::string& item_id, bool played) const;
    // Deletes an item and its files from the disk of the server.
    void delete_item(const std::string& item_id) const;

private:
    // The space of the disk of the recordings. Throws when the user is not an administrator.
    std::optional<DiskSpace> recordings_disk() const;
    std::string authorization() const;
    std::string request(const std::string& method, const std::string& path_and_query,
                        const std::string& body = "") const;

    std::string base_url_;
    ClientInfo client_;
    std::string token_;
    std::string user_id_;
    std::shared_ptr<HttpTransport> transport_;
    // Shared by the copies of the client. The settings change it while a worker thread reads it.
    std::shared_ptr<std::atomic<bool>> transcode_ = std::make_shared<std::atomic<bool>>(false);

    LiveSession playback_info(const std::string& item_id, const std::string& media_source_id, bool live) const;
};

// A server that answered the discovery request.
struct DiscoveredServer {
    std::string id;
    std::string name;
    std::string url;  // For example "http://192.0.2.10:8096".
};

// Sends the discovery request on UDP port 7359 and collects the answers for timeout_ms. A server
// that answers more than one time is in the list one time.
std::vector<DiscoveredServer> discover_servers(int timeout_ms = 3000);

// Makes a server URL from text that a person typed. It adds "http://" when there is no scheme.
// An http URL without a port gets the default port 8096. Returns an empty string when the text
// has no host.
std::string normalize_server_url(const std::string& text);

}  // namespace twinlead::jellyfin
