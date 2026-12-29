#include <doctest/doctest.h>

#include "twinlead/saved_servers.hpp"

using namespace twinlead;

namespace {

SavedServer server(const std::string& type, const std::string& url, const std::string& id = "")
{
    SavedServer s;
    s.type = type;
    s.url = url;
    s.id = id;
    s.name = "Example";
    return s;
}

}  // namespace

TEST_CASE("same_server matches on the id when both have one, else on the URL")
{
    CHECK(same_server(server("", "http://192.0.2.10:8089/"), server("channels", "HTTP://192.0.2.10:8089")));
    CHECK_FALSE(same_server(server("", "http://192.0.2.10:8089"), server("plex", "http://192.0.2.10:8089")));
    // A Plex server with a new address is the same server.
    CHECK(same_server(server("plex", "https://192-0-2-10.example.plex.direct:32400", "machine-1"),
                      server("plex", "http://192.0.2.11:32400", "machine-1")));
    CHECK_FALSE(same_server(server("plex", "http://192.0.2.10:32400", "machine-1"),
                            server("plex", "http://192.0.2.10:32400", "machine-2")));
    CHECK(same_server(server("plex", "http://192.0.2.10:32400", "machine-1"), server("plex", "http://192.0.2.10:32400")));
}

TEST_CASE("read_saved_servers starts with the current server only when the list is missing")
{
    auto current = server("plex", "http://192.0.2.10:32400", "machine-1");
    auto missing = read_saved_servers(nlohmann::json::object(), current);
    REQUIRE(missing.size() == 1);
    CHECK(missing[0].id == "machine-1");
    CHECK(read_saved_servers(nlohmann::json{{"servers", "bad"}}, current).size() == 1);
    // Forgetting every server must not bring the current one back.
    CHECK(read_saved_servers(nlohmann::json{{"servers", nlohmann::json::array()}}, current).empty());
    CHECK(read_saved_servers(nlohmann::json::object(), SavedServer{}).empty());
}

TEST_CASE("read_saved_servers skips entries with no URL and repeats, and the JSON keeps the values")
{
    auto config = nlohmann::json::parse(R"({"servers": [
        {"name": "Den", "url": "http://192.0.2.20:8089", "type": ""},
        {"name": "No URL", "type": "plex"},
        {"name": "Den again", "url": "http://192.0.2.20:8089/", "type": "channels"},
        {"name": "Media", "url": "http://192.0.2.30:8096", "type": "jellyfin", "user": "user-1", "token": "secret"},
        "not an object"]})");
    auto servers = read_saved_servers(config, SavedServer{});
    REQUIRE(servers.size() == 2);
    CHECK(servers[0].name == "Den");
    CHECK(servers[1].user == "user-1");
    CHECK(servers[1].token == "secret");

    auto json = saved_servers_json(servers);
    CHECK(json[0] == nlohmann::json{{"name", "Den"}, {"url", "http://192.0.2.20:8089"}, {"type", ""}});
    CHECK(json[1]["token"] == "secret");
    CHECK_FALSE(json[0].contains("id"));
}

TEST_CASE("put_first moves a server to the start, and forget_server removes it")
{
    std::vector<SavedServer> servers = {server("", "http://192.0.2.20:8089"), server("plex", "http://192.0.2.10:32400", "m1")};
    auto plex = server("plex", "http://192.0.2.11:32400", "m1");
    plex.token = "new";
    put_first(servers, plex);
    REQUIRE(servers.size() == 2);
    CHECK(servers[0].url == "http://192.0.2.11:32400");
    CHECK(servers[0].token == "new");
    forget_server(servers, server("", "http://192.0.2.20:8089/"));
    REQUIRE(servers.size() == 1);
    CHECK(servers[0].type == "plex");
}

TEST_CASE("A stream preference belongs to one channel of one saved server")
{
    auto a = server("plex", "http://192.0.2.10:32400", "machine-a");
    auto b = server("plex", "http://192.0.2.11:32400", "machine-b");
    GuideChannelInfo channel;
    channel.number = "7";
    channel.id = "station";
    channel.device_id = "first";
    auto first = channel_key(channel);
    channel.device_id = "second";
    auto second = channel_key(channel);
    a.transcode_channel[first] = true;
    a.transcode_channel[second] = false;
    auto json = saved_servers_json({a, b});
    auto saved = read_saved_servers({{"servers", json}}, {});
    REQUIRE(saved.size() == 2);
    CHECK(saved[0].transcode_channel.at(first));
    CHECK_FALSE(saved[0].transcode_channel.at(second));
    CHECK(saved[1].transcode_channel.empty());
    put_first(saved, server("plex", "http://192.0.2.12:32400", "machine-a"));
    CHECK(saved[0].transcode_channel.at(first));
    forget_server(saved, a);
    REQUIRE(saved.size() == 1);
    CHECK(saved[0].transcode_channel.empty());
}
