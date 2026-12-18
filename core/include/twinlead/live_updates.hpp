// Live updates: the app keeps one connection open to the server, and the server tells the app
// when the recording schedule or the recordings change. The app then loads them again.
//
// - Channels DVR: GET /dvr/events/subscribe. The answer stays open and has one JSON object on
//   each line, for example {"Type": "jobs.created", "Name": "<job id>"}.
// - Jellyfin: the WebSocket /socket, with the Authorization header of the client.
// - Plex: the WebSocket /:/websockets/notifications, with the X-Plex-Token header.
//
// The rules are the same as in the Xbox and Windows app.

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "twinlead/backend.hpp"

namespace twinlead {

// The changes of one notice. A notice can have more than one change.
enum LiveChange : int {
    kNoChange = 0,
    kScheduleChange = 1,    // The scheduled recordings and the series rules.
    kRecordingsChange = 2,  // The recorded files.
    kAllChanges = kScheduleChange | kRecordingsChange,
};

// The changes of one notice of each server.
int channels_event_change(const nlohmann::json& event);
int jellyfin_message_change(const nlohmann::json& message);
int plex_notification_change(const nlohmann::json& notification);
int live_change(LiveServer server, const nlohmann::json& message);

// Splits the Channels DVR event stream into JSON objects. A line that is not JSON is skipped.
class EventLineReader {
public:
    std::vector<nlohmann::json> feed(const std::string& data);

private:
    std::string pending_;
};

// Collects the changes for 600 ms after the first one, so that many notices give one reload.
class ChangeBatcher {
public:
    static constexpr int64_t kWindowMs = 600;
    void add(int changes, int64_t now_ms);
    // The changes when the window has ended, else kNoChange.
    int take(int64_t now_ms);

private:
    int pending_ = kNoChange;
    int64_t start_ms_ = 0;
};

// The wait before the next connection: 1 second, then twice as long each time, 64 seconds at most.
int next_reconnect_seconds(int seconds);

// WebSocket frames (RFC 6455).
namespace websocket {

enum Opcode : int { kContinuation = 0, kText = 1, kBinary = 2, kClose = 8, kPing = 9, kPong = 10 };

// A frame from the client. The client must mask each frame. mask has 4 bytes.
std::string encode_frame(int opcode, const std::string& payload, const uint8_t mask[4]);

struct Message {
    int opcode = kText;
    std::string payload;
};

// Reads the frames of the server. A text or binary message that comes in more than one frame
// is joined. Throws std::runtime_error for a frame that is not valid.
class Reader {
public:
    static constexpr uint64_t kMaxMessage = 16 * 1024 * 1024;
    void feed(const std::string& data) { buffer_ += data; }
    std::optional<Message> next();

private:
    std::string buffer_;
    std::string partial_;
    int partial_opcode_ = -1;
};

std::string base64(const std::string& data);

// The HTTP request that asks for the upgrade. key is the Sec-WebSocket-Key value.
std::string handshake_request(const std::string& url, const std::vector<std::string>& headers,
                              const std::string& key, const std::string& user_agent);

}  // namespace websocket

// Keeps the connection of a feed in a thread, and opens it again after an error. on_change gets
// the changes of each batch, in that thread. After the connection opens again, it gets
// kAllChanges, because notices can be lost while there is no connection.
//
// on_reachable tells, in that thread, when the server answers and when it stops. The server is
// not reachable when the app cannot connect to it, or when an open stream ends. The server is
// reachable when the stream opens, and also when it answers with an error status, for example
// a server without live updates. The value is given only when it changes.
class LiveUpdates {
public:
    LiveUpdates(LiveFeed feed, std::function<void(int)> on_change, std::function<void(const std::string&)> on_log,
                std::function<void(bool)> on_reachable = nullptr);
    // Stops the thread and waits for it. This can take up to approximately 1 second.
    ~LiveUpdates();
    LiveUpdates(const LiveUpdates&) = delete;
    LiveUpdates& operator=(const LiveUpdates&) = delete;

private:
    void run();
    void read_events(bool& opened, bool& answered);
    void read_websocket(bool& opened, bool& answered);
    void deliver(int changes);
    void set_reachable(bool reachable);

    LiveFeed feed_;
    std::function<void(int)> on_change_;
    std::function<void(const std::string&)> on_log_;
    std::function<void(bool)> on_reachable_;
    int reachable_ = -1;  // -1 before the first value.
    std::atomic<bool> stop_{false};
    ChangeBatcher batcher_;
    bool connected_before_ = false;
    std::thread thread_;
};

}  // namespace twinlead
