// The connection of LiveUpdates. It uses libcurl, because each target has it. libcurl of the
// Switch (7.69) and of macOS has no WebSocket support, so a WebSocket uses the raw connection of
// CURLOPT_CONNECT_ONLY and the frames of live_updates.cpp.

#include <curl/curl.h>
#include <poll.h>

#include <chrono>
#include <random>

#include "twinlead/http.hpp"
#include "twinlead/live_updates.hpp"

namespace twinlead {
namespace {

constexpr int kWaitMs = 250;
// A WebSocket sends a ping at this interval. When nothing comes for kSilentSeconds, the
// connection is dead, for example after the computer was asleep.
constexpr int kPingSeconds = 30;
constexpr int kSilentSeconds = 90;

int64_t now_ms()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Easy {
    CURL* handle = curl_easy_init();
    ~Easy() { curl_easy_cleanup(handle); }
};

int check_stop(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return static_cast<std::atomic<bool>*>(user)->load() ? 1 : 0;
}

void common_options(CURL* curl, std::atomic<bool>* stop, char* error)
{
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
    // The connection is quiet for a long time. TCP keep-alive finds a dead connection.
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPIDLE, 30L);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPINTVL, 15L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, check_stop);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, stop);
}

struct EventsContext {
    EventLineReader reader;
    LiveServer server;
    ChangeBatcher* batcher;
};

size_t write_events(char* data, size_t size, size_t count, void* user)
{
    auto* context = static_cast<EventsContext*>(user);
    for (const auto& event : context->reader.feed(std::string(data, size * count))) {
        context->batcher->add(live_change(context->server, event), now_ms());
    }
    return size * count;
}

// Waits until the socket can be read (or written), or the time ends.
void wait_socket(curl_socket_t socket, bool write, int ms)
{
    pollfd fd{};
    fd.fd = socket;
    fd.events = write ? POLLOUT : POLLIN;
    poll(&fd, 1, ms);
}

}  // namespace

LiveUpdates::LiveUpdates(LiveFeed feed, std::function<void(int)> on_change, std::function<void(const std::string&)> on_log,
                         std::function<void(bool)> on_reachable)
    : feed_(std::move(feed)),
      on_change_(std::move(on_change)),
      on_log_(std::move(on_log)),
      on_reachable_(std::move(on_reachable))
{
    // The transport calls curl_global_init one time. Make one before the thread starts.
    CurlTransport transport;
    thread_ = std::thread([this] { run(); });
}

LiveUpdates::~LiveUpdates()
{
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void LiveUpdates::deliver(int changes)
{
    if (changes != kNoChange && !stop_ && on_change_) on_change_(changes);
}

void LiveUpdates::set_reachable(bool reachable)
{
    if (stop_ || reachable_ == (int)reachable) return;
    reachable_ = reachable;
    if (on_reachable_) on_reachable_(reachable);
}

void LiveUpdates::run()
{
    int wait_seconds = 0;
    while (!stop_) {
        bool opened = false;
        bool answered = false;
        try {
            if (feed_.server == LiveServer::ChannelsDvr) {
                read_events(opened, answered);
            } else {
                read_websocket(opened, answered);
            }
            if (!stop_ && on_log_) on_log_("The live updates connection closed");
        } catch (const std::exception& error) {
            if (!stop_ && on_log_) on_log_(std::string("Live updates: ") + error.what());
        }
        // Changes that came just before the end still count.
        deliver(batcher_.take(INT64_MAX));
        // A stream that ended, or no answer: the server went away. An error status: the server
        // is there, but it has no live updates for the app.
        set_reachable(!opened && answered);
        wait_seconds = opened ? 1 : next_reconnect_seconds(wait_seconds);
        for (int64_t end = now_ms() + wait_seconds * 1000LL; !stop_ && now_ms() < end;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(kWaitMs));
        }
    }
}

void LiveUpdates::read_events(bool& opened, bool& answered)
{
    Easy easy;
    CURLM* multi = curl_multi_init();
    if (!easy.handle || !multi) {
        if (multi) curl_multi_cleanup(multi);
        throw std::runtime_error("curl_easy_init failed");
    }
    char error[CURL_ERROR_SIZE] = {};
    EventsContext context{EventLineReader(), feed_.server, &batcher_};
    std::string url = feed_.url;
    curl_easy_setopt(easy.handle, CURLOPT_URL, url.c_str());
    common_options(easy.handle, &stop_, error);
    struct curl_slist* headers = nullptr;
    for (const auto& line : feed_.headers) headers = curl_slist_append(headers, line.c_str());
    if (headers) curl_easy_setopt(easy.handle, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy.handle, CURLOPT_USERAGENT, CurlTransport::default_user_agent.c_str());
    curl_easy_setopt(easy.handle, CURLOPT_WRITEFUNCTION, write_events);
    curl_easy_setopt(easy.handle, CURLOPT_WRITEDATA, &context);
    curl_easy_setopt(easy.handle, CURLOPT_FAILONERROR, 1L);
    curl_multi_add_handle(multi, easy.handle);

    std::string failure;
    int running = 1;
    while (!stop_ && running) {
        curl_multi_perform(multi, &running);
        if (!opened) {
            long status = 0;
            curl_easy_getinfo(easy.handle, CURLINFO_RESPONSE_CODE, &status);
            if (status >= 100) answered = true;
            if (status == 200) {
                opened = true;
                set_reachable(true);
                if (on_log_) on_log_("Live updates connected");
                if (connected_before_) batcher_.add(kAllChanges, now_ms());
                connected_before_ = true;
            }
        }
        deliver(batcher_.take(now_ms()));
        if (running) curl_multi_poll(multi, nullptr, 0, kWaitMs, nullptr);
    }
    int left = 0;
    while (CURLMsg* message = curl_multi_info_read(multi, &left)) {
        if (message->msg == CURLMSG_DONE && message->data.result != CURLE_OK && !stop_) {
            failure = error[0] ? error : curl_easy_strerror(message->data.result);
        }
    }
    curl_multi_remove_handle(multi, easy.handle);
    curl_multi_cleanup(multi);
    curl_slist_free_all(headers);
    if (!failure.empty()) throw std::runtime_error(failure);
}

void LiveUpdates::read_websocket(bool& opened, bool& answered)
{
    Easy easy;
    if (!easy.handle) throw std::runtime_error("curl_easy_init failed");
    char error[CURL_ERROR_SIZE] = {};
    curl_easy_setopt(easy.handle, CURLOPT_URL, feed_.url.c_str());
    common_options(easy.handle, &stop_, error);
    curl_easy_setopt(easy.handle, CURLOPT_CONNECT_ONLY, 1L);
    CURLcode code = curl_easy_perform(easy.handle);
    if (code != CURLE_OK) {
        throw std::runtime_error(error[0] ? error : curl_easy_strerror(code));
    }
    curl_socket_t socket = CURL_SOCKET_BAD;
    curl_easy_getinfo(easy.handle, CURLINFO_ACTIVESOCKET, &socket);
    if (socket == CURL_SOCKET_BAD) throw std::runtime_error("No socket");

    std::random_device random;
    auto send_all = [&](const std::string& data) {
        size_t done = 0;
        int64_t end = now_ms() + 10000;
        while (done < data.size()) {
            size_t sent = 0;
            CURLcode result = curl_easy_send(easy.handle, data.data() + done, data.size() - done, &sent);
            if (result == CURLE_AGAIN) {
                if (stop_ || now_ms() > end) throw std::runtime_error("Cannot send to the server");
                wait_socket(socket, true, kWaitMs);
                continue;
            }
            if (result != CURLE_OK) throw std::runtime_error(curl_easy_strerror(result));
            done += sent;
        }
    };
    auto send_frame = [&](int opcode, const std::string& payload) {
        uint8_t mask[4];
        uint32_t value = random();
        for (int i = 0; i < 4; i++) mask[i] = (uint8_t)(value >> (8 * i));
        send_all(websocket::encode_frame(opcode, payload, mask));
    };

    std::string key_bytes;
    for (int i = 0; i < 16; i++) key_bytes += (char)(random() & 0xff);
    send_all(websocket::handshake_request(feed_.url, feed_.headers, websocket::base64(key_bytes),
                                          CurlTransport::default_user_agent));

    websocket::Reader reader;
    std::string head;
    bool upgraded = false;
    int64_t last_data = now_ms();
    int64_t last_ping = now_ms();
    char buffer[16384];
    while (!stop_) {
        size_t received = 0;
        CURLcode result = curl_easy_recv(easy.handle, buffer, sizeof(buffer), &received);
        int64_t now = now_ms();
        if (result == CURLE_AGAIN) {
            if (!upgraded && now - last_data > 15000) throw std::runtime_error("The server did not answer");
            if (upgraded && now - last_data > kSilentSeconds * 1000LL) throw std::runtime_error("No data from the server");
            if (upgraded && now - last_ping >= kPingSeconds * 1000LL) {
                send_frame(websocket::kPing, "");
                if (!feed_.keep_alive.empty()) send_frame(websocket::kText, feed_.keep_alive);
                last_ping = now;
            }
            deliver(batcher_.take(now));
            wait_socket(socket, false, kWaitMs);
            continue;
        }
        if (result != CURLE_OK) throw std::runtime_error(curl_easy_strerror(result));
        if (received == 0) return;  // The server closed the connection.
        last_data = now;
        std::string data(buffer, received);
        if (!upgraded) {
            head += data;
            size_t end = head.find("\r\n\r\n");
            if (end == std::string::npos) {
                if (head.size() > 65536) throw std::runtime_error("The answer has no end of headers");
                continue;
            }
            std::string status = head.substr(0, head.find("\r\n"));
            answered = true;
            if (status.find(" 101") == std::string::npos) {
                throw std::runtime_error("The server refused the WebSocket: " + status);
            }
            upgraded = true;
            opened = true;
            set_reachable(true);
            if (on_log_) on_log_("Live updates connected");
            if (connected_before_) batcher_.add(kAllChanges, now);
            connected_before_ = true;
            data = head.substr(end + 4);
            head.clear();
        }
        reader.feed(data);
        while (auto message = reader.next()) {
            if (message->opcode == websocket::kPing) {
                send_frame(websocket::kPong, message->payload);
            } else if (message->opcode == websocket::kClose) {
                return;
            } else if (message->opcode == websocket::kText) {
                auto json = nlohmann::json::parse(message->payload, nullptr, false);
                batcher_.add(live_change(feed_.server, json), now);
            }
        }
        deliver(batcher_.take(now));
    }
}

}  // namespace twinlead
