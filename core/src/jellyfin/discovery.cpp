// The discovery of Jellyfin servers: a UDP broadcast of "Who is JellyfinServer?" to port 7359.
// Each server answers with JSON: {"Address": "http://...", "Id": "...", "Name": "..."}.

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>

#ifndef __SWITCH__
#include <ifaddrs.h>
#include <net/if.h>
#endif

#include <nlohmann/json.hpp>

#include "twinlead/jellyfin/client.hpp"

namespace twinlead::jellyfin {
namespace {

constexpr uint16_t kDiscoveryPort = 7359;
constexpr int kDefaultPort = 8096;
constexpr char kQuery[] = "Who is JellyfinServer?";

// The addresses for the query: the broadcast address of each network and, on the desktop, this
// computer. A server on this computer does not always answer a broadcast.
std::vector<in_addr> query_addresses()
{
    std::vector<in_addr> result;
    in_addr all;
    all.s_addr = htonl(INADDR_BROADCAST);
    result.push_back(all);
#ifndef __SWITCH__
    in_addr loopback;
    loopback.s_addr = htonl(INADDR_LOOPBACK);
    result.push_back(loopback);
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (ifaddrs* item = list; item; item = item->ifa_next) {
            if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET || !item->ifa_broadaddr) continue;
            if (!(item->ifa_flags & IFF_UP) || !(item->ifa_flags & IFF_BROADCAST)) continue;
            result.push_back(((const sockaddr_in*)item->ifa_broadaddr)->sin_addr);
        }
        freeifaddrs(list);
    }
#endif
    return result;
}

void send_query(int socket, const std::vector<in_addr>& addresses)
{
    for (const auto& address : addresses) {
        sockaddr_in target{};
        target.sin_family = AF_INET;
        target.sin_port = htons(kDiscoveryPort);
        target.sin_addr = address;
        sendto(socket, kQuery, sizeof(kQuery) - 1, 0, (const sockaddr*)&target, sizeof(target));
    }
}

// Replaces the host of a URL, and keeps its scheme and its port. An empty URL gets the default
// port.
std::string with_host(const std::string& url, const std::string& host)
{
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return "http://" + host + ":" + std::to_string(kDefaultPort);
    }
    size_t start = scheme + 3;
    size_t end = url.find_first_of(":/", start);
    return url.substr(0, start) + host + (end == std::string::npos ? "" : url.substr(end));
}

}  // namespace

std::vector<DiscoveredServer> discover_servers(int timeout_ms)
{
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        throw std::runtime_error(std::string("Cannot make a UDP socket: ") + std::strerror(errno));
    }
    int on = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    bind(sock, (const sockaddr*)&local, sizeof(local));

    const auto addresses = query_addresses();
    std::vector<DiscoveredServer> result;

    using clock = std::chrono::steady_clock;
    const auto end = clock::now() + std::chrono::milliseconds(timeout_ms);
    auto nextQuery = clock::now();
    char buffer[4096];

    while (true) {
        auto now = clock::now();
        if (now >= end) break;
        if (now >= nextQuery) {
            send_query(sock, addresses);
            nextQuery = now + std::chrono::seconds(1);
        }
        auto wait = std::min(end, nextQuery) - now;
        pollfd item{sock, POLLIN, 0};
        int ready = poll(&item, 1, (int)std::chrono::duration_cast<std::chrono::milliseconds>(wait).count() + 1);
        if (ready <= 0 || !(item.revents & POLLIN)) continue;

        sockaddr_in from{};
        socklen_t fromLength = sizeof(from);
        ssize_t received = recvfrom(sock, buffer, sizeof(buffer), 0, (sockaddr*)&from, &fromLength);
        if (received <= 0) continue;
        try {
            auto answer = nlohmann::json::parse(std::string(buffer, (size_t)received));
            DiscoveredServer server;
            server.id = answer.value("Id", "");
            server.name = answer.value("Name", "");
            server.url = answer.value("Address", "");
            // A server can give an address that is not on this network. The address that sent
            // the answer always is.
            bool loopbackUrl = server.url.find("://127.") != std::string::npos ||
                               server.url.find("://localhost") != std::string::npos;
            if (server.url.empty() || (loopbackUrl && from.sin_addr.s_addr != htonl(INADDR_LOOPBACK))) {
                char text[INET_ADDRSTRLEN] = "";
                inet_ntop(AF_INET, &from.sin_addr, text, sizeof(text));
                server.url = with_host(server.url, text);
            }
            if (server.id.empty() || std::any_of(result.begin(), result.end(), [&](const DiscoveredServer& known) {
                    return known.id == server.id;
                })) {
                continue;
            }
            result.push_back(std::move(server));
        } catch (const std::exception&) {
            // Not a Jellyfin answer.
        }
    }
    close(sock);
    std::sort(result.begin(), result.end(),
              [](const DiscoveredServer& a, const DiscoveredServer& b) { return a.name < b.name; });
    return result;
}

std::string normalize_server_url(const std::string& text) { return twinlead::normalize_server_url(text, kDefaultPort); }

}  // namespace twinlead::jellyfin
