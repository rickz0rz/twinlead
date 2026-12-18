#include <stdexcept>

#include "twinlead/live_updates.hpp"

namespace twinlead {
namespace {

using json = nlohmann::json;

std::string text(const json& object, const char* key)
{
    if (!object.is_object()) return {};
    auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

// A list of objects. Plex sends one object instead of a list when there is only one.
std::vector<json> objects(const json& object, const char* key)
{
    std::vector<json> result;
    if (!object.is_object()) return result;
    auto found = object.find(key);
    if (found == object.end()) return result;
    if (found->is_array()) {
        for (const auto& item : *found) {
            if (item.is_object()) result.push_back(item);
        }
    } else if (found->is_object()) {
        result.push_back(*found);
    }
    return result;
}

bool non_empty_list(const json& object, const char* key)
{
    auto found = object.find(key);
    return found != object.end() && found->is_array() && !found->empty();
}

int64_t integer(const json& object, const char* key)
{
    auto found = object.find(key);
    if (found == object.end()) return -1;
    if (found->is_number_integer()) return found->get<int64_t>();
    if (found->is_string()) {
        try {
            return std::stoll(found->get<std::string>());
        } catch (const std::exception&) {
        }
    }
    return -1;
}

}  // namespace

int channels_event_change(const json& event)
{
    std::string type = text(event, "Type");
    std::string group = type.substr(0, type.find('.'));
    if (group == "jobs" || group == "rules") return kScheduleChange;
    if (group == "files" || group == "groups" || group == "upnext") return kRecordingsChange;
    return kNoChange;
}

int jellyfin_message_change(const json& message)
{
    std::string type = text(message, "MessageType");
    if (type == "TimerCreated" || type == "TimerCancelled" || type == "SeriesTimerCreated" ||
        type == "SeriesTimerCancelled") {
        return kScheduleChange;
    }
    if (type == "LibraryChanged") {
        auto data = message.find("Data");
        if (data != message.end() && data->is_object() &&
            (non_empty_list(*data, "ItemsAdded") || non_empty_list(*data, "ItemsUpdated") ||
             non_empty_list(*data, "ItemsRemoved"))) {
            return kRecordingsChange;
        }
    }
    return kNoChange;
}

int plex_notification_change(const json& notification)
{
    if (!notification.is_object()) return kNoChange;
    auto found = notification.find("NotificationContainer");
    if (found == notification.end() || !found->is_object()) return kNoChange;
    const json& container = *found;
    std::string type = text(container, "type");
    if (type == "provider.subscription.change") {
        return kScheduleChange;
    }
    if (type == "activity") {
        // The server processes the subscriptions after each change, also after a change that it
        // makes itself, for example for a new airing of a show.
        for (const auto& item : objects(container, "ActivityNotification")) {
            auto activity = item.find("Activity");
            if (text(item, "event") == "ended" && activity != item.end() &&
                text(*activity, "type") == "provider.subscriptions.process") {
                return kScheduleChange;
            }
        }
        return kNoChange;
    }
    if (type == "timeline") {
        // A movie (1) or an episode (4) of a library that is now ready (5) or deleted (9).
        for (const auto& entry : objects(container, "TimelineEntry")) {
            int64_t state = integer(entry, "state");
            int64_t item_type = integer(entry, "type");
            if (text(entry, "identifier") == "com.plexapp.plugins.library" && (state == 5 || state == 9) &&
                (item_type == 1 || item_type == 4)) {
                return kRecordingsChange;
            }
        }
    }
    return kNoChange;
}

int live_change(LiveServer server, const json& message)
{
    switch (server) {
    case LiveServer::ChannelsDvr:
        return channels_event_change(message);
    case LiveServer::Jellyfin:
        return jellyfin_message_change(message);
    case LiveServer::Plex:
        return plex_notification_change(message);
    }
    return kNoChange;
}

std::vector<json> EventLineReader::feed(const std::string& data)
{
    pending_ += data;
    std::vector<json> events;
    size_t start = 0;
    size_t end;
    while ((end = pending_.find('\n', start)) != std::string::npos) {
        std::string line = pending_.substr(start, end - start);
        start = end + 1;
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
        auto event = json::parse(line, nullptr, false);
        if (event.is_object()) events.push_back(std::move(event));
    }
    pending_.erase(0, start);
    // A line with no end that is too long is not an event.
    if (pending_.size() > 1024 * 1024) pending_.clear();
    return events;
}

void ChangeBatcher::add(int changes, int64_t now_ms)
{
    if (changes == kNoChange) return;
    if (pending_ == kNoChange) start_ms_ = now_ms;
    pending_ |= changes;
}

int ChangeBatcher::take(int64_t now_ms)
{
    if (pending_ == kNoChange || now_ms - start_ms_ < kWindowMs) return kNoChange;
    int changes = pending_;
    pending_ = kNoChange;
    return changes;
}

int next_reconnect_seconds(int seconds) { return seconds <= 0 ? 1 : std::min(seconds * 2, 64); }

namespace websocket {

std::string encode_frame(int opcode, const std::string& payload, const uint8_t mask[4])
{
    std::string frame;
    frame += (char)(0x80 | (opcode & 0x0f));
    uint64_t size = payload.size();
    if (size < 126) {
        frame += (char)(0x80 | size);
    } else if (size <= 0xffff) {
        frame += (char)(0x80 | 126);
        frame += (char)(size >> 8);
        frame += (char)(size & 0xff);
    } else {
        frame += (char)(0x80 | 127);
        for (int shift = 56; shift >= 0; shift -= 8) frame += (char)((size >> shift) & 0xff);
    }
    for (int i = 0; i < 4; i++) frame += (char)mask[i];
    for (size_t i = 0; i < payload.size(); i++) frame += (char)(payload[i] ^ mask[i % 4]);
    return frame;
}

std::optional<Message> Reader::next()
{
    while (true) {
        auto byte = [this](size_t i) { return (uint8_t)buffer_[i]; };
        if (buffer_.size() < 2) return std::nullopt;
        bool fin = byte(0) & 0x80;
        int opcode = byte(0) & 0x0f;
        bool masked = byte(1) & 0x80;
        uint64_t size = byte(1) & 0x7f;
        size_t header = 2;
        if (size == 126) {
            if (buffer_.size() < 4) return std::nullopt;
            size = ((uint64_t)byte(2) << 8) | byte(3);
            header = 4;
        } else if (size == 127) {
            if (buffer_.size() < 10) return std::nullopt;
            size = 0;
            for (int i = 0; i < 8; i++) size = (size << 8) | byte(2 + i);
            header = 10;
        }
        if (size > kMaxMessage) throw std::runtime_error("The WebSocket frame is too large");
        size_t mask_at = header;
        if (masked) header += 4;
        if (buffer_.size() < header + size) return std::nullopt;
        std::string payload = buffer_.substr(header, (size_t)size);
        if (masked) {
            for (size_t i = 0; i < payload.size(); i++) payload[i] = (char)(payload[i] ^ buffer_[mask_at + i % 4]);
        }
        buffer_.erase(0, header + (size_t)size);

        if (opcode >= kClose) {
            if (!fin) throw std::runtime_error("A WebSocket control frame is in parts");
            return Message{opcode, std::move(payload)};
        }
        if (opcode == kContinuation) {
            if (partial_opcode_ < 0) throw std::runtime_error("A WebSocket continuation frame has no start");
        } else {
            if (opcode != kText && opcode != kBinary) throw std::runtime_error("Unknown WebSocket opcode");
            if (partial_opcode_ >= 0) throw std::runtime_error("A WebSocket message starts before the last one ends");
            partial_opcode_ = opcode;
            partial_.clear();
        }
        partial_ += payload;
        if (partial_.size() > kMaxMessage) throw std::runtime_error("The WebSocket message is too large");
        if (fin) {
            Message message{partial_opcode_, std::move(partial_)};
            partial_.clear();
            partial_opcode_ = -1;
            return message;
        }
    }
}

std::string base64(const std::string& data)
{
    static const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < data.size(); i += 3) {
        uint32_t n = ((uint8_t)data[i] << 16) | ((uint8_t)data[i + 1] << 8) | (uint8_t)data[i + 2];
        out += digits[(n >> 18) & 63];
        out += digits[(n >> 12) & 63];
        out += digits[(n >> 6) & 63];
        out += digits[n & 63];
    }
    if (i + 1 == data.size()) {
        uint32_t n = (uint8_t)data[i] << 16;
        out += digits[(n >> 18) & 63];
        out += digits[(n >> 12) & 63];
        out += "==";
    } else if (i + 2 == data.size()) {
        uint32_t n = ((uint8_t)data[i] << 16) | ((uint8_t)data[i + 1] << 8);
        out += digits[(n >> 18) & 63];
        out += digits[(n >> 12) & 63];
        out += digits[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

std::string handshake_request(const std::string& url, const std::vector<std::string>& headers, const std::string& key,
                              const std::string& user_agent)
{
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) throw std::invalid_argument("The URL has no scheme");
    size_t path_at = url.find('/', scheme + 3);
    std::string host = url.substr(scheme + 3, path_at == std::string::npos ? std::string::npos : path_at - scheme - 3);
    std::string path = path_at == std::string::npos ? "/" : url.substr(path_at);
    std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + host +
                          "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
                          "\r\nSec-WebSocket-Version: 13\r\n";
    if (!user_agent.empty()) request += "User-Agent: " + user_agent + "\r\n";
    for (const auto& line : headers) request += line + "\r\n";
    return request + "\r\n";
}

}  // namespace websocket
}  // namespace twinlead
