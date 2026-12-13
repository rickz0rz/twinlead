#include "twinlead/channelsdvr/discovery.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace twinlead::channelsdvr {
namespace {

constexpr uint16_t kTypeA = 1;
constexpr uint16_t kTypePtr = 12;
constexpr uint16_t kTypeTxt = 16;
constexpr uint16_t kTypeSrv = 33;
constexpr uint16_t kClassIn = 1;
constexpr uint16_t kDefaultPort = 8089;
const std::vector<std::string> kServiceLabels = {"_channels_dvr", "_tcp", "local"};

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

// A name as its labels, for example {"Living Room", "_channels_dvr", "_tcp", "local"}.
using Labels = std::vector<std::string>;

std::string key(const Labels& labels)
{
    std::string result;
    for (const auto& label : labels) {
        result += lower(label) + ".";
    }
    return result;
}

// Reads DNS data. Each read returns false when the data is too short or not valid.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    size_t position() const { return position_; }
    void seek(size_t position) { position_ = position; }

    bool u16(uint16_t& value)
    {
        if (position_ + 2 > size_) return false;
        value = (uint16_t)((data_[position_] << 8) | data_[position_ + 1]);
        position_ += 2;
        return true;
    }

    bool u32(uint32_t& value)
    {
        uint16_t high, low;
        if (!u16(high) || !u16(low)) return false;
        value = ((uint32_t)high << 16) | low;
        return true;
    }

    // Reads a name. A name can point to an earlier name in the packet (compression).
    bool name(Labels& labels)
    {
        labels.clear();
        size_t position = position_;
        bool jumped = false;
        // A limit on the pointers stops a loop in a packet that is not valid.
        for (int jumps = 0; jumps < 32;) {
            if (position >= size_) return false;
            uint8_t length = data_[position];
            if (length == 0) {
                if (!jumped) position_ = position + 1;
                return true;
            }
            if ((length & 0xC0) == 0xC0) {
                if (position + 1 >= size_) return false;
                size_t target = ((size_t)(length & 0x3F) << 8) | data_[position + 1];
                if (!jumped) position_ = position + 2;
                jumped = true;
                jumps++;
                position = target;
                continue;
            }
            if ((length & 0xC0) != 0 || position + 1 + length > size_) return false;
            labels.emplace_back((const char*)data_ + position + 1, length);
            position += 1 + length;
        }
        return false;
    }

private:
    const uint8_t* data_;
    size_t size_;
    size_t position_ = 0;
};

void append_name(std::vector<uint8_t>& packet, const Labels& labels)
{
    for (const auto& label : labels) {
        packet.push_back((uint8_t)label.size());
        packet.insert(packet.end(), label.begin(), label.end());
    }
    packet.push_back(0);
}

void append_u16(std::vector<uint8_t>& packet, uint16_t value)
{
    packet.push_back((uint8_t)(value >> 8));
    packet.push_back((uint8_t)value);
}

// The IPv4 addresses of this device, to send the query on each network.
std::vector<in_addr> local_addresses()
{
    std::vector<in_addr> result;
#ifdef __SWITCH__
    // gethostid() gives the address of the current network connection.
    in_addr address;
    address.s_addr = (in_addr_t)gethostid();
    if (address.s_addr != 0 && address.s_addr != htonl(INADDR_LOOPBACK)) {
        result.push_back(address);
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) {
        return result;
    }
    for (ifaddrs* item = list; item; item = item->ifa_next) {
        if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET) continue;
        if (!(item->ifa_flags & IFF_UP) || (item->ifa_flags & IFF_LOOPBACK) || !(item->ifa_flags & IFF_MULTICAST)) {
            continue;
        }
        result.push_back(((const sockaddr_in*)item->ifa_addr)->sin_addr);
    }
    freeifaddrs(list);
#endif
    return result;
}

// Sends the query to the mDNS group on the default network and on each local address.
void send_query(int socket, const std::vector<uint8_t>& query, const std::vector<in_addr>& addresses)
{
    sockaddr_in group{};
    group.sin_family = AF_INET;
    group.sin_port = htons(5353);
    inet_pton(AF_INET, "224.0.0.251", &group.sin_addr);

    // Some systems have no default route for multicast. Then this send fails, and the sends on
    // each address below do the work.
    sendto(socket, query.data(), query.size(), 0, (const sockaddr*)&group, sizeof(group));
    for (const auto& address : addresses) {
        if (setsockopt(socket, IPPROTO_IP, IP_MULTICAST_IF, &address, sizeof(address)) == 0) {
            sendto(socket, query.data(), query.size(), 0, (const sockaddr*)&group, sizeof(group));
        }
    }
}

}  // namespace

std::string DiscoveredServer::url() const { return "http://" + address + ":" + std::to_string(port); }

std::vector<uint8_t> MdnsBrowser::make_query()
{
    std::vector<uint8_t> packet;
    append_u16(packet, 0x4353);  // ID. A responder copies it into a response to a legacy unicast query.
    append_u16(packet, 0);       // Flags: a standard query.
    append_u16(packet, 1);       // One question.
    append_u16(packet, 0);
    append_u16(packet, 0);
    append_u16(packet, 0);
    append_name(packet, kServiceLabels);
    append_u16(packet, kTypePtr);
    append_u16(packet, kClassIn);
    return packet;
}

bool MdnsBrowser::add_response(const uint8_t* data, size_t size, const std::string& source_address)
{
    Reader reader(data, size);
    uint16_t id, flags, questions, answers, authorities, additionals;
    if (!reader.u16(id) || !reader.u16(flags) || !reader.u16(questions) || !reader.u16(answers) ||
        !reader.u16(authorities) || !reader.u16(additionals)) {
        return false;
    }
    if (!(flags & 0x8000)) {
        return false;  // A query, not a response.
    }

    Labels name;
    for (int i = 0; i < questions; i++) {
        uint16_t type, klass;
        if (!reader.name(name) || !reader.u16(type) || !reader.u16(klass)) return false;
    }

    const std::string service = key(kServiceLabels);
    int records = answers + authorities + additionals;
    for (int i = 0; i < records; i++) {
        uint16_t type, klass, length;
        uint32_t ttl;
        if (!reader.name(name) || !reader.u16(type) || !reader.u16(klass) || !reader.u32(ttl) ||
            !reader.u16(length)) {
            return false;
        }
        size_t start = reader.position();
        if (start + length > size) return false;
        // The top bit of the class is the mDNS "cache flush" bit.
        if ((klass & 0x7FFF) == kClassIn) {
            std::string owner = key(name);
            if (type == kTypePtr && owner == service) {
                Labels instance;
                if (reader.name(instance) && !instance.empty() && ttl > 0) {
                    instances_[key(instance)] = {instance.front(), source_address};
                }
            } else if (type == kTypeSrv) {
                uint16_t priority, weight, port;
                Labels target;
                if (reader.u16(priority) && reader.u16(weight) && reader.u16(port) && reader.name(target)) {
                    std::string host;
                    for (const auto& label : target) host += label + ".";
                    services_[owner] = {host, port};
                }
            } else if (type == kTypeTxt) {
                // TXT data is a list of strings, each with a length byte. Find "version=".
                size_t position = start;
                while (position < start + length) {
                    size_t item = data[position];
                    if (position + 1 + item > start + length) break;
                    std::string text((const char*)data + position + 1, item);
                    if (text.rfind("version=", 0) == 0) {
                        versions_[owner] = text.substr(8);
                    }
                    position += 1 + item;
                }
            } else if (type == kTypeA && length == 4) {
                char text[INET_ADDRSTRLEN];
                if (inet_ntop(AF_INET, data + start, text, sizeof(text))) {
                    addresses_[owner] = text;
                }
            }
        }
        reader.seek(start + length);
    }
    return true;
}

std::vector<DiscoveredServer> MdnsBrowser::servers() const
{
    std::vector<DiscoveredServer> result;
    for (const auto& [instanceKey, instance] : instances_) {
        DiscoveredServer server;
        server.name = instance.name;
        server.address = instance.source_address;
        server.port = kDefaultPort;
        if (auto found = services_.find(instanceKey); found != services_.end()) {
            server.host = found->second.target;
            server.port = found->second.port;
            if (auto address = addresses_.find(lower(server.host)); address != addresses_.end()) {
                server.address = address->second;
            }
        }
        if (auto version = versions_.find(instanceKey); version != versions_.end()) {
            server.version = version->second;
        }
        if (!server.address.empty()) {
            result.push_back(std::move(server));
        }
    }
    std::sort(result.begin(), result.end(),
              [](const DiscoveredServer& a, const DiscoveredServer& b) { return lower(a.name) < lower(b.name); });
    return result;
}

std::vector<DiscoveredServer> discover_servers(int timeout_ms)
{
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        throw std::runtime_error(std::string("Cannot make a UDP socket: ") + std::strerror(errno));
    }
    // Bind to any port, so that the responses come back to this socket.
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    bind(sock, (const sockaddr*)&local, sizeof(local));

    const auto query = MdnsBrowser::make_query();
    const auto addresses = local_addresses();
    MdnsBrowser browser;

    using clock = std::chrono::steady_clock;
    const auto end = clock::now() + std::chrono::milliseconds(timeout_ms);
    auto nextQuery = clock::now();
    uint8_t buffer[9000];

    while (true) {
        auto now = clock::now();
        if (now >= end) break;
        if (now >= nextQuery) {
            send_query(sock, query, addresses);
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
        char text[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &from.sin_addr, text, sizeof(text));
        browser.add_response(buffer, (size_t)received, text);
    }
    close(sock);
    return browser.servers();
}

std::string normalize_server_url(const std::string& text)
{
    std::string url;
    for (char c : text) {
        if (!std::isspace((unsigned char)c)) url += c;
    }
    if (url.empty()) {
        return "";
    }
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        url = "http://" + url;
        scheme = 4;
    }
    size_t hostStart = scheme + 3;
    while (url.size() > hostStart && url.back() == '/') {
        url.pop_back();
    }
    size_t pathStart = url.find('/', hostStart);
    std::string authority = url.substr(hostStart, pathStart == std::string::npos ? std::string::npos : pathStart - hostStart);
    if (authority.empty()) {
        return "";
    }
    // An IPv6 address is in brackets, so a ":" after "]" is the port.
    size_t closing = authority.rfind(']');
    size_t colon = authority.rfind(':');
    bool hasPort = colon != std::string::npos && (closing == std::string::npos || colon > closing);
    // Only http gets the default port. An https URL is often a remote address on port 443.
    if (!hasPort && url.rfind("http://", 0) == 0) {
        url.insert(hostStart + authority.size(), ":" + std::to_string(kDefaultPort));
    }
    return url;
}

}  // namespace twinlead::channelsdvr
