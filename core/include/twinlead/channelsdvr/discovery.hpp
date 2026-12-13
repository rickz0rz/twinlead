// Finds Channels DVR servers on the local network with multicast DNS (Bonjour).
//
// A Channels DVR server announces the service type "_channels_dvr._tcp". The client sends one
// query to the mDNS group from a normal UDP port. RFC 6762 calls this a "legacy unicast" query:
// each server sends its response directly to that port. Thus the client does not join the
// multicast group and does not use port 5353.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace twinlead::channelsdvr {

struct DiscoveredServer {
    std::string name;     // The name that the server announces, for example "Living Room".
    std::string host;     // The host name from the SRV record, for example "living-room.local.".
    std::string address;  // The IPv4 address, for example "192.0.2.10".
    uint16_t port = 0;
    std::string version;  // The server version from the TXT record. Can be empty.

    // "http://<address>:<port>".
    std::string url() const;
};

// Collects the records of mDNS responses and makes the list of servers from them.
class MdnsBrowser {
public:
    // The query for the PTR records of the Channels DVR service.
    static std::vector<uint8_t> make_query();

    // Reads the records of one response packet. source_address is the IPv4 address of the sender.
    // Returns false when the packet is not a valid DNS response.
    bool add_response(const uint8_t* data, size_t size, const std::string& source_address);

    // The servers found so far, sorted by name.
    std::vector<DiscoveredServer> servers() const;

private:
    struct Instance {
        std::string name;
        std::string source_address;
    };
    struct Service {
        std::string target;
        uint16_t port = 0;
    };

    std::map<std::string, Instance> instances_;  // Key: the instance name in lowercase.
    std::map<std::string, Service> services_;    // Key: the instance name in lowercase.
    std::map<std::string, std::string> versions_;
    std::map<std::string, std::string> addresses_;  // Key: the host name in lowercase.
};

// Sends the query, then collects responses for timeout_ms. It sends the query again each second,
// because UDP can lose packets. Throws std::runtime_error when it cannot make a socket.
std::vector<DiscoveredServer> discover_servers(int timeout_ms = 3000);

// Makes a server URL from text that a person typed. It adds "http://" when there is no scheme. An
// http URL without a port gets the default port 8089. It removes spaces and a "/" at the end.
// Returns an empty string when the text has no host.
std::string normalize_server_url(const std::string& text);

}  // namespace twinlead::channelsdvr
