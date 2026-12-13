#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "twinlead/channelsdvr/discovery.hpp"

using namespace twinlead;
using namespace twinlead::channelsdvr;

namespace {

// Builds DNS packets for the tests.
struct Packet {
    std::vector<uint8_t> bytes;

    void u16(uint16_t value)
    {
        bytes.push_back((uint8_t)(value >> 8));
        bytes.push_back((uint8_t)value);
    }
    void u32(uint32_t value)
    {
        u16((uint16_t)(value >> 16));
        u16((uint16_t)value);
    }
    // Writes a name and returns its offset, for a compression pointer later.
    size_t name(const std::vector<std::string>& labels, int pointer = -1)
    {
        size_t offset = bytes.size();
        for (const auto& label : labels) {
            bytes.push_back((uint8_t)label.size());
            bytes.insert(bytes.end(), label.begin(), label.end());
        }
        if (pointer >= 0) {
            u16((uint16_t)(0xC000 | pointer));
        } else {
            bytes.push_back(0);
        }
        return offset;
    }
    void header(uint16_t flags, uint16_t answers, uint16_t additionals)
    {
        u16(0x4353);
        u16(flags);
        u16(0);
        u16(answers);
        u16(0);
        u16(additionals);
    }
    void record(uint16_t type, uint32_t ttl, const std::vector<uint8_t>& data)
    {
        u16(type);
        u16(0x8001);  // Class IN with the cache flush bit.
        u32(ttl);
        u16((uint16_t)data.size());
        bytes.insert(bytes.end(), data.begin(), data.end());
    }
};

// A response like the one a server sends: PTR, SRV, TXT and A, with compressed names.
std::vector<uint8_t> server_response(const std::string& instance, const std::string& host, uint16_t port,
                                     const std::vector<uint8_t>& address)
{
    Packet p;
    p.header(0x8400, 1, 3);

    size_t service = p.name({"_channels_dvr", "_tcp", "local"});
    p.u16(12);
    p.u16(1);
    p.u32(10);
    // The PTR data is the instance name, which points to the service name.
    size_t lengthAt = p.bytes.size();
    p.u16(0);
    size_t instanceAt = p.bytes.size();
    p.name({instance}, (int)service);
    p.bytes[lengthAt + 1] = (uint8_t)(p.bytes.size() - instanceAt);

    // SRV on the instance name, with the target host.
    p.u16((uint16_t)(0xC000 | instanceAt));
    Packet srv;
    srv.u16(0);
    srv.u16(0);
    srv.u16(port);
    srv.name({host, "local"});
    p.record(33, 120, srv.bytes);

    // TXT on the instance name.
    p.u16((uint16_t)(0xC000 | instanceAt));
    std::vector<uint8_t> txt;
    for (std::string item : {std::string("os=darwin"), std::string("version=2026.10.24.0621")}) {
        txt.push_back((uint8_t)item.size());
        txt.insert(txt.end(), item.begin(), item.end());
    }
    p.record(16, 4500, txt);

    // A on the host name.
    p.name({host, "local"});
    p.record(1, 120, address);
    return p.bytes;
}

}  // namespace

TEST_CASE("the query asks for the PTR records of the Channels DVR service")
{
    auto query = MdnsBrowser::make_query();
    REQUIRE(query.size() == 12 + 26 + 4);
    CHECK(query[5] == 1);  // One question.
    std::string name(query.begin() + 12, query.begin() + 12 + 26);
    CHECK(name == std::string("\x0d_channels_dvr\x04_tcp\x05local\x00", 26));
    CHECK(query[query.size() - 3] == 12);  // PTR.
}

TEST_CASE("a response gives the name, address, port and version of a server")
{
    MdnsBrowser browser;
    auto packet = server_response("Living Room", "living-room", 8089, {192, 0, 2, 10});
    REQUIRE(browser.add_response(packet.data(), packet.size(), "192.0.2.99"));

    auto servers = browser.servers();
    REQUIRE(servers.size() == 1);
    CHECK(servers[0].name == "Living Room");
    CHECK(servers[0].host == "living-room.local.");
    CHECK(servers[0].address == "192.0.2.10");
    CHECK(servers[0].port == 8089);
    CHECK(servers[0].version == "2026.10.24.0621");
    CHECK(servers[0].url() == "http://192.0.2.10:8089");
}

TEST_CASE("responses from two servers give two servers, sorted by name")
{
    MdnsBrowser browser;
    auto first = server_response("Office", "office", 8089, {192, 0, 2, 20});
    auto second = server_response("basement", "basement", 9000, {192, 0, 2, 30});
    browser.add_response(first.data(), first.size(), "192.0.2.20");
    browser.add_response(second.data(), second.size(), "192.0.2.30");
    // The same server can answer more than one time.
    browser.add_response(first.data(), first.size(), "192.0.2.20");

    auto servers = browser.servers();
    REQUIRE(servers.size() == 2);
    CHECK(servers[0].name == "basement");
    CHECK(servers[0].url() == "http://192.0.2.30:9000");
    CHECK(servers[1].name == "Office");
}

TEST_CASE("a PTR record without SRV and A records uses the sender address and the default port")
{
    Packet p;
    p.header(0x8400, 1, 0);
    size_t service = p.name({"_channels_dvr", "_tcp", "local"});
    Packet data;
    data.name({"Den"});
    // The instance name ends with a pointer to the service name, at the same offset in the packet.
    data.bytes.pop_back();
    data.u16((uint16_t)(0xC000 | service));
    p.u16(12);
    p.u16(1);
    p.u32(10);
    p.u16((uint16_t)data.bytes.size());
    p.bytes.insert(p.bytes.end(), data.bytes.begin(), data.bytes.end());

    MdnsBrowser browser;
    REQUIRE(browser.add_response(p.bytes.data(), p.bytes.size(), "192.0.2.40"));
    auto servers = browser.servers();
    REQUIRE(servers.size() == 1);
    CHECK(servers[0].name == "Den");
    CHECK(servers[0].url() == "http://192.0.2.40:8089");
}

TEST_CASE("packets that are not valid responses are refused")
{
    MdnsBrowser browser;
    auto query = MdnsBrowser::make_query();
    CHECK_FALSE(browser.add_response(query.data(), query.size(), "192.0.2.1"));

    auto packet = server_response("Living Room", "living-room", 8089, {192, 0, 2, 10});
    CHECK_FALSE(browser.add_response(packet.data(), 20, "192.0.2.1"));

    // A name that points to itself.
    Packet loop;
    loop.header(0x8400, 1, 0);
    loop.u16(0xC00C);
    loop.u16(12);
    loop.u16(1);
    loop.u32(10);
    loop.u16(0);
    CHECK_FALSE(browser.add_response(loop.bytes.data(), loop.bytes.size(), "192.0.2.1"));
    CHECK(browser.servers().empty());
}

TEST_CASE("typed server addresses become full URLs")
{
    CHECK(normalize_server_url("192.0.2.10") == "http://192.0.2.10:8089");
    CHECK(normalize_server_url(" dvr.local ") == "http://dvr.local:8089");
    CHECK(normalize_server_url("192.0.2.10:9000") == "http://192.0.2.10:9000");
    CHECK(normalize_server_url("http://192.0.2.10:8089/") == "http://192.0.2.10:8089");
    CHECK(normalize_server_url("https://dvr.example.com") == "https://dvr.example.com");
    CHECK(normalize_server_url("[2001:db8::1]") == "http://[2001:db8::1]:8089");
    CHECK(normalize_server_url("[2001:db8::1]:9000") == "http://[2001:db8::1]:9000");
    CHECK(normalize_server_url("") == "");
    CHECK(normalize_server_url("http://") == "");
}
