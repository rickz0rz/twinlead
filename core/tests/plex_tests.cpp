// Tests of the Plex client. The responses are made-up data in the format of Plex Media Server
// 1.43 and plex.tv. They contain no real server, account or station.

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <map>

#include "twinlead/channelsdvr/client.hpp"
#include "twinlead/channelsdvr/backend.hpp"
#include "twinlead/plex/backend.hpp"
#include "twinlead/plex/client.hpp"

using namespace twinlead;

namespace {

struct Sent {
    std::string method;
    std::string url;
    std::vector<std::string> headers;

    bool has_header(const std::string& line) const
    {
        for (const auto& header : headers) {
            if (header == line) {
                return true;
            }
        }
        return false;
    }
};

// Answers each known "<method> <path>" with a body, and all other requests with 404. The path
// does not include the query.
class PlexTransport : public HttpTransport {
public:
    std::map<std::string, HttpResponse> routes;
    std::vector<Sent> sent;

    HttpResponse get(const std::string& url) override { return send_with_headers("GET", url, {}); }
    HttpResponse send(const std::string& method, const std::string& url, const std::string&) override
    {
        return send_with_headers(method, url, {});
    }
    // The body of each request, in the order of sent.
    std::vector<std::string> bodies;

    HttpResponse send_with_headers(const std::string& method, const std::string& url,
                                   const std::vector<std::string>& headers, const std::string& body = "") override
    {
        sent.push_back({method, url, headers});
        bodies.push_back(body);
        auto path = url.substr(url.find('/', url.find("://") + 3));
        path = path.substr(0, path.find('?'));
        auto route = routes.find(method + " " + path);
        return route == routes.end() ? HttpResponse{404, "<html>404 Not Found</html>"} : route->second;
    }
};

plex::ClientInfo client_info()
{
    plex::ClientInfo info;
    info.identifier = "test-client";
    info.version = "1.0.0";
    info.platform = "Test";
    info.device_name = "Test Device";
    return info;
}

const char* kDvrs = R"json({"MediaContainer": {"size": 1, "Dvr": [{
  "key": "7", "uuid": "dvr-uuid", "epgIdentifier": "tv.plex.providers.epg.cloud:7",
  "lineupTitle": "Example Lineup", "language": "eng",
  "Device": [{"key": "11", "make": "Silicondust", "model": "HDHomeRun FLEX 4K", "tuners": "4", "status": "alive",
    "uri": "http://192.0.2.20:80",
    "ChannelMapping": [
      {"channelKey": "lineup1-chanA", "deviceIdentifier": "4.1", "enabled": "1", "lineupIdentifier": "4.1"},
      {"channelKey": "lineup1-chanB", "deviceIdentifier": "4.2", "enabled": "0", "lineupIdentifier": "4.2"}]}]}]}})json";

const char* kChannels = R"json({"MediaContainer": {"size": 3, "Channel": [
  {"id": "lineup1-chanA", "gridKey": "lineup1-chanA", "vcn": "4.1", "title": "Network A", "callSign": "WAAA",
   "thumb": "https://images.example/a.png", "language": "en", "isHd": true},
  {"id": "lineup1-chanB", "gridKey": "lineup1-chanB", "vcn": "4.2", "title": "Network B", "callSign": "WAAADT2"},
  {"id": "lineup1-chanC", "gridKey": "lineup1-chanC", "vcn": "009", "title": "Network C", "callSign": "WCCC"}]}})json";

// The episode airs on two channels. The movie starts before the episode on channel A.
const char* kGrid = R"json({"MediaContainer": {"size": 2, "Metadata": [
  {"type": "episode", "title": "The Pilot", "grandparentTitle": "Example Show", "summary": "A summary.",
   "guid": "plex://episode/e1", "grandparentGuid": "plex://show/s1", "parentIndex": 2, "index": 5,
   "originallyAvailableAt": "2026-01-02 20:00:00", "contentRating": "TV-PG",
   "Genre": [{"tag": "Comedy"}, {"tag": "Sitcom"}],
   "Image": [{"type": "coverPoster", "url": "https://images.example/poster.jpg"},
             {"type": "background", "url": "https://images.example/art.jpg"},
             {"type": "snapshot", "url": "https://images.example/still.jpg"}],
   "Media": [
     {"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "channelCallSign": "WAAA",
      "channelTitle": "004 WAAA (Network A)", "channelThumb": "https://images.example/a.png",
      "beginsAt": 1767229200, "endsAt": 1767231000, "premiere": "1"},
     {"channelIdentifier": "lineup1-chanC", "channelVcn": "9.1", "channelCallSign": "WCCC",
      "beginsAt": 1767232800, "endsAt": 1767234600}]},
  {"type": "movie", "title": "Example Movie", "year": 1999, "guid": "plex://movie/m1",
   "Genre": [{"tag": "Movies"}, {"tag": "Drama"}],
   "Image": [{"type": "coverPoster", "url": "https://images.example/movie.jpg"}],
   "Media": [{"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "channelCallSign": "WAAA",
              "beginsAt": 1767225600, "endsAt": 1767229200}]}]}})json";

const char* kTune = R"json({"MediaContainer": {"size": 1, "MediaSubscription": [{"key": "100", "type": 4,
  "MediaGrabOperation": [{"key": "/media/grabbers/operations/lineup1-chanA-test-client", "grabberProtocol": "livetv",
    "status": "inprogress",
    "Metadata": {"key": "/livetv/sessions/session-1", "ratingKey": "9001", "live": 1,
      "Media": [{"uuid": "session-1", "protocol": "hls", "container": "mpegts",
                 "videoCodec": "mpeg2video", "audioCodec": "ac3"}]}}]}]}})json";

struct Fixture {
    std::shared_ptr<PlexTransport> transport = std::make_shared<PlexTransport>();
    plex::Client client{"http://192.0.2.10:32400/", "secret-token", client_info(), transport};

    plex::Dvr dvr()
    {
        transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
        return client.dvrs().at(0);
    }
};

}  // namespace

TEST_CASE_FIXTURE(Fixture, "requests send JSON, client and token headers")
{
    transport->routes["GET /"] = {200, R"json({"MediaContainer": {"friendlyName": "Test Server"}})json"};
    CHECK(client.friendly_name() == "Test Server");
    const auto& sent = transport->sent.at(0);
    CHECK(sent.url == "http://192.0.2.10:32400/");
    CHECK(sent.has_header("Accept: application/json"));
    CHECK(sent.has_header("X-Plex-Client-Identifier: test-client"));
    CHECK(sent.has_header("X-Plex-Product: twinlead"));
    CHECK(sent.has_header("X-Plex-Token: secret-token"));
}

TEST_CASE_FIXTURE(Fixture, "dvrs reads the devices and the channel mappings")
{
    auto value = dvr();
    CHECK(value.key == "7");
    CHECK(value.epg_identifier == "tv.plex.providers.epg.cloud:7");
    CHECK(value.lineup_title == "Example Lineup");
    REQUIRE(value.devices.size() == 1);
    CHECK(value.devices[0].tuners == 4);
    CHECK(value.devices[0].channels.at(0).device_channel == "4.1");
    CHECK(value.can_tune("lineup1-chanA"));
    CHECK_FALSE(value.can_tune("lineup1-chanB"));  // The mapping is not enabled.
    CHECK_FALSE(value.can_tune("lineup1-chanC"));  // No device has the channel.
}

TEST_CASE_FIXTURE(Fixture, "channels hides the channels that no tuner can tune")
{
    auto value = dvr();
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    auto channels = client.channels(value);
    REQUIRE(channels.size() == 3);
    CHECK(channels[0].id == "lineup1-chanA");
    CHECK(channels[0].number == "4.1");
    CHECK(channels[0].name == "Network A");
    CHECK(channels[0].call_sign == "WAAA");
    CHECK(channels[0].device_id == "7");
    CHECK(channels[0].hd);
    CHECK_FALSE(channels[1].hd);
    CHECK_FALSE(channels[0].hidden);
    CHECK(channels[1].hidden);
    CHECK(channels[2].hidden);
}

TEST_CASE_FIXTURE(Fixture, "guide asks for the window and makes one airing for each channel")
{
    auto value = dvr();
    transport->routes["GET /tv.plex.providers.epg.cloud:7/grid"] = {200, kGrid};
    auto guide = client.guide(value, 1767225600, 3 * 3600);
    CHECK(transport->sent.back().url ==
          "http://192.0.2.10:32400/tv.plex.providers.epg.cloud:7/grid?type=1%2C4&sort=beginsAt"
          "&endsAt%3E=1767225601&beginsAt%3C=1767236399");

    REQUIRE(guide.size() == 2);
    const auto& a = guide[0];
    CHECK(a.channel.id == "lineup1-chanA");
    CHECK(a.channel.number == "4.1");
    CHECK(a.channel.call_sign == "WAAA");
    CHECK_FALSE(a.channel.hidden);
    REQUIRE(a.airings.size() == 2);

    // The airings are in time order, so the movie is first.
    const auto& movie = a.airings[0];
    CHECK(movie.title == "Example Movie");
    CHECK(movie.duration == 3600);
    CHECK(movie.release_year == 1999);
    CHECK(movie.movie_id == "plex://movie/m1");
    CHECK(movie.categories == std::vector<std::string>{"Movie"});
    CHECK(movie.image == "https://images.example/movie.jpg");

    const auto& episode = a.airings[1];
    CHECK(episode.source == "plex");
    CHECK(episode.channel == "4.1");
    CHECK(episode.time == 1767229200);
    CHECK(episode.duration == 1800);
    CHECK(episode.title == "Example Show");
    CHECK(episode.episode_title == "The Pilot");
    CHECK(episode.series_id == "plex://show/s1");
    CHECK(episode.season_number == 2);
    CHECK(episode.episode_number == 5);
    CHECK(episode.original_date == "2026-01-02");
    CHECK(episode.content_rating == "TV-PG");
    CHECK(episode.image == "https://images.example/still.jpg");
    CHECK(episode.genres == std::vector<std::string>{"Comedy", "Sitcom"});
    CHECK(episode.tags == std::vector<std::string>{"New"});

    const auto& c = guide[1];
    CHECK(c.channel.id == "lineup1-chanC");
    CHECK(c.channel.hidden);
    REQUIRE(c.airings.size() == 1);
    CHECK(c.airings[0].time == 1767232800);
    CHECK(c.airings[0].tags.empty());
}

TEST_CASE_FIXTURE(Fixture, "an episode title that repeats the show title is empty")
{
    auto value = dvr();
    transport->routes["GET /tv.plex.providers.epg.cloud:7/grid"] = {200, R"json({"MediaContainer": {"Metadata": [
      {"type": "episode", "title": "Evening News", "grandparentTitle": "Evening News",
       "Media": [{"channelIdentifier": "lineup1-chanA", "beginsAt": 1767225600, "endsAt": 1767227400}]}]}})json"};
    auto guide = client.guide(value, 1767225600, 3600);
    REQUIRE(guide.size() == 1);
    CHECK(guide[0].airings.at(0).title == "Evening News");
    CHECK(guide[0].airings.at(0).episode_title.empty());
}

TEST_CASE_FIXTURE(Fixture, "guide rejects an empty window")
{
    auto value = dvr();
    CHECK_THROWS_AS(client.guide(value, 0, 0), std::invalid_argument);
}

TEST_CASE_FIXTURE(Fixture, "tune sends the playback session and reads the live session")
{
    auto value = dvr();
    transport->routes["POST /livetv/dvrs/7/channels/lineup1-chanA/tune"] = {200, kTune};
    auto session = client.tune(value, "lineup1-chanA", "play-1");
    CHECK(transport->sent.back().has_header("X-Plex-Session-Identifier: play-1"));
    CHECK(session.id == "session-1");
    CHECK(session.playback_session == "play-1");
    CHECK(session.grab_key == "/media/grabbers/operations/lineup1-chanA-test-client");
    CHECK(session.key == "/livetv/sessions/session-1");
    CHECK(session.rating_key == "9001");
    CHECK(session.video_codec == "mpeg2video");
    CHECK(session.audio_codec == "ac3");

    CHECK_THROWS_AS(client.tune(value, "lineup1-chanA", ""), std::invalid_argument);
}

TEST_CASE_FIXTURE(Fixture, "a failed tune throws TuneError with the message of the server")
{
    auto value = dvr();
    transport->routes["POST /livetv/dvrs/7/channels/lineup1-chanA/tune"] = {
        200, R"json({"MediaContainer": {"size": 0, "message": "Could not tune channel.", "status": -1}})json"};
    try {
        client.tune(value, "lineup1-chanA", "play-1");
        FAIL("expected TuneError");
    } catch (const plex::TuneError& error) {
        CHECK(std::string(error.what()) == "Could not tune channel.");
    }
}

TEST_CASE_FIXTURE(Fixture, "the stream URL uses the session, the profile and the token")
{
    plex::LiveSession session;
    session.id = "session-1";
    session.playback_session = "play-1";
    auto url = client.live_stream_url(session);
    CHECK(url.rfind("http://192.0.2.10:32400/video/:/transcode/universal/start.m3u8?", 0) == 0);
    CHECK(url.find("path=%2Flivetv%2Fsessions%2Fsession-1") != std::string::npos);
    CHECK(url.find("&session=play-1") != std::string::npos);
    CHECK(url.find("X-Plex-Session-Identifier=play-1") != std::string::npos);
    CHECK(url.find("X-Plex-Client-Profile-Name=Generic") != std::string::npos);
    CHECK(url.find("videoCodec%3Dh264%2Chevc%2Cmpeg2video") != std::string::npos);
    CHECK(url.find("X-Plex-Token=secret-token") != std::string::npos);
    CHECK(transport->sent.empty());
}

TEST_CASE_FIXTURE(Fixture, "the stream request has the token in a header and not in the URL")
{
    plex::LiveSession session;
    session.id = "session-1";
    session.playback_session = "play-1";
    auto stream = client.live_stream(session);
    CHECK(stream.url.rfind("http://192.0.2.10:32400/video/:/transcode/universal/start.m3u8?", 0) == 0);
    CHECK(stream.url.find("X-Plex-Session-Identifier=play-1") != std::string::npos);
    CHECK(stream.url.find("secret-token") == std::string::npos);
    CHECK(stream.url.find("X-Plex-Token") == std::string::npos);
    REQUIRE(stream.headers.size() == 1);
    CHECK(stream.headers[0] == "X-Plex-Token: secret-token");
    CHECK(stream.buffer_seconds > 0);
}

TEST_CASE_FIXTURE(Fixture, "with transcode, live TV and recordings are converted to H.264 and AAC")
{
    plex::LiveSession session;
    session.id = "session-1";
    session.playback_session = "play-1";
    CHECK(client.live_stream(session).url.find("directStream=1") != std::string::npos);

    session.transcode = true;
    auto live = client.live_stream(session).url;
    CHECK(live.find("directStream=0&directStreamAudio=0") != std::string::npos);
    CHECK(live.find("maxVideoBitrate=8000") != std::string::npos);
    CHECK(live.find("videoCodec%3Dh264%26audioCodec%3Daac%29") != std::string::npos);

    transport->routes["GET /video/:/transcode/universal/decision"] = {200, "{}"};
    auto recording = client.transcoded_stream("1234", "play-2");
    CHECK(transport->sent.back().url.find("/video/:/transcode/universal/decision?hasMDE=1&path=%2Flibrary%2Fmetadata%2F1234") !=
          std::string::npos);
    CHECK(recording.url.find("path=%2Flibrary%2Fmetadata%2F1234") != std::string::npos);
    CHECK(recording.url.find("session=play-2") != std::string::npos);
    CHECK(recording.url.find("secret-token") == std::string::npos);
    REQUIRE(recording.headers.size() == 1);
    CHECK(recording.headers[0] == "X-Plex-Token: secret-token");

    plex::Client copy = client;

    // 404: the server ended the conversion already.
    copy.stop_transcode("play-2");
    CHECK(transport->sent.back().url == "http://192.0.2.10:32400/video/:/transcode/universal/stop?session=play-2");
}

TEST_CASE_FIXTURE(Fixture, "commercial_markers reads only the commercial markers, in seconds")
{
    transport->routes["GET /library/metadata/1234"] = {200, R"json({"MediaContainer": {"Metadata": [{
      "ratingKey": "1234", "Marker": [
        {"type": "commercial", "startTimeOffset": 1124000, "endTimeOffset": 1339500},
        {"type": "intro", "startTimeOffset": 0, "endTimeOffset": 30000},
        {"type": "commercial", "startTimeOffset": 300000, "endTimeOffset": 420000}]}]}})json"};
    auto breaks = client.commercial_markers("1234");
    CHECK(transport->sent.back().url.find("/library/metadata/1234?includeMarkers=1") != std::string::npos);
    REQUIRE(breaks.size() == 2);
    CHECK(breaks[0] == std::pair<double, double>(300, 420));
    CHECK(breaks[1] == std::pair<double, double>(1124, 1339.5));
}

TEST_CASE_FIXTURE(Fixture, "timeline and stop send the session requests")
{
    plex::LiveSession session;
    session.id = "session-1";
    session.playback_session = "play-1";
    session.grab_key = "/media/grabbers/operations/op-1";
    session.key = "/livetv/sessions/session-1";
    session.rating_key = "9001";

    transport->routes["POST /:/timeline"] = {200, ""};
    client.timeline(session, plex::PlayState::Playing, 12000);
    CHECK(transport->sent.back().url == "http://192.0.2.10:32400/:/timeline?ratingKey=9001"
                                        "&key=%2Flivetv%2Fsessions%2Fsession-1&state=playing&time=12000");
    CHECK(transport->sent.back().has_header("X-Plex-Session-Identifier: play-1"));

    // The server ended the transcode already (404), so stop() continues with the grab.
    transport->routes["DELETE /media/grabbers/operations/op-1"] = {200, ""};
    client.stop(session);
    REQUIRE(transport->sent.size() == 3);
    CHECK(transport->sent[1].url == "http://192.0.2.10:32400/video/:/transcode/universal/stop?session=play-1");
    CHECK(transport->sent[2].method == "DELETE");
    CHECK(transport->sent[2].url == "http://192.0.2.10:32400/media/grabbers/operations/op-1");
}

TEST_CASE_FIXTURE(Fixture, "an error does not show the token of the query")
{
    try {
        client.dvrs();
        FAIL("expected ApiError");
    } catch (const ApiError& error) {
        CHECK(error.status() == 404);
        CHECK(error.path() == "/livetv/dvrs");
    }
}

TEST_CASE("the account makes a PIN, reads the token and lists only servers")
{
    auto transport = std::make_shared<PlexTransport>();
    plex::Account account(client_info(), transport, "https://account.example/");
    transport->routes["POST /api/v2/pins"] = {
        201, R"json({"id": 42, "code": "AB12", "expiresAt": "2026-01-01T00:15:00Z", "authToken": null})json"};
    transport->routes["GET /api/v2/pins/42"] = {200, R"json({"id": 42, "code": "AB12", "authToken": "new-token"})json"};

    auto pin = account.create_pin();
    CHECK(pin.id == 42);
    CHECK(pin.code == "AB12");
    CHECK_FALSE(pin.claimed());
    CHECK(transport->sent.at(0).url == "https://account.example/api/v2/pins");
    CHECK_FALSE(transport->sent.at(0).has_header("X-Plex-Token: "));

    pin = account.check_pin(42);
    CHECK(pin.claimed());
    CHECK(pin.auth_token == "new-token");

    transport->routes["GET /api/v2/user"] = {401, ""};
    CHECK_FALSE(account.token_valid("old-token"));
    transport->routes["GET /api/v2/user"] = {200, "{}"};
    CHECK(account.token_valid("new-token"));
    CHECK(transport->sent.back().has_header("X-Plex-Token: new-token"));
    transport->routes["GET /api/v2/user"] = {503, ""};
    CHECK_THROWS_AS(account.token_valid("new-token"), ApiError);

    transport->routes["GET /api/v2/resources"] = {200, R"json([
      {"name": "Test Server", "provides": "server", "clientIdentifier": "machine-1", "productVersion": "1.43.6",
       "accessToken": "server-token", "owned": true, "connections": [
         {"uri": "https://relay.example:8443", "address": "198.51.100.1", "port": 8443, "protocol": "https",
          "local": false, "relay": true},
         {"uri": "https://203-0-113-5.example.plex.direct:32400", "address": "203.0.113.5", "port": 32400,
          "protocol": "https", "local": false, "relay": false},
         {"uri": "https://192-0-2-10.example.plex.direct:32400", "address": "192.0.2.10", "port": 32400,
          "protocol": "https", "local": true, "relay": false}]},
      {"name": "Test Player", "provides": "player,pubsub-player", "clientIdentifier": "player-1", "owned": true}])json"};
    auto servers = account.servers("new-token");
    REQUIRE(servers.size() == 1);
    CHECK(servers[0].name == "Test Server");
    CHECK(servers[0].machine_identifier == "machine-1");
    CHECK(servers[0].access_token == "server-token");
    CHECK(servers[0].owned);
    REQUIRE(servers[0].connections.size() == 3);
    CHECK(servers[0].connections[0].address == "192.0.2.10");
    CHECK(servers[0].connections[1].address == "203.0.113.5");
    CHECK(servers[0].connections[2].relay);
}

TEST_CASE("new identifiers have the UUID format and are different")
{
    auto a = plex::new_identifier();
    auto b = plex::new_identifier();
    CHECK(a.size() == 36);
    CHECK(a[8] == '-');
    CHECK(a[14] == '4');
    CHECK(a != b);
}

TEST_CASE("the Plex backend shows each channel of the lineup with its airings")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/grid"] = {200, kGrid};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);

    CHECK(backend.server_type() == "plex");
    CHECK((backend.channels_dvr() == nullptr));
    CHECK(backend.channel_collections().empty());

    auto guide = backend.guide(1767225600, 3 * 60 * 60);
    REQUIRE(guide.size() == 3);
    CHECK(guide[0].channel.id == "lineup1-chanA");
    CHECK(guide[0].channel.name == "Network A");
    CHECK(guide[0].channel.device_id == "7");
    CHECK_FALSE(guide[0].channel.hidden);
    CHECK(guide[0].airings.size() == 2);
    // The mapping of channel B is not enabled.
    CHECK(guide[1].channel.hidden);
    CHECK(guide[1].airings.empty());
    // No tuner device has channel C, but the guide has an airing for it.
    CHECK(guide[2].channel.hidden);
    // The lineup number of channel C is "009".
    CHECK(guide[2].channel.number == "9");
    CHECK(guide[2].airings.size() == 1);

    // A second guide request uses the lineup that the backend keeps.
    size_t before = transport->sent.size();
    backend.guide(1767225600 + 3 * 60 * 60, 3 * 60 * 60);
    REQUIRE(transport->sent.size() == before + 1);
    CHECK(transport->sent.back().url.find("/grid?") != std::string::npos);
}

TEST_CASE("the Plex backend can keep the zeros at the start of channel numbers")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/grid"] = {200, kGrid};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::BackendOptions options;
    options.strip_leading_zeros = false;
    plex::Backend backend(client, options);

    auto guide = backend.guide(1767225600, 3 * 60 * 60);
    REQUIRE(guide.size() == 3);
    CHECK(guide[0].channel.number == "4.1");
    CHECK(guide[2].channel.number == "009");
}

TEST_CASE("the Plex backend marks the favorite channels of plex.tv and changes the full list")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/grid"] = {200, kGrid};
    transport->routes["GET /"] = {200, R"({"MediaContainer": {"machineIdentifier": "machine-1"}})"};
    // A favorite of this DVR, a favorite of another server and a favorite of the Plex channels.
    transport->routes["GET /settings/favoriteChannels"] = {200, R"json({"MediaContainer": {"FavoriteChannel": [
      {"source": "server://machine-1/tv.plex.providers.epg.cloud:7", "id": "lineup1-chanA", "title": "Network A",
       "thumb": "", "vcn": "4.1"},
      {"source": "server://machine-2/tv.plex.providers.epg.cloud:3", "id": "lineup1-chanB", "title": "Other",
       "thumb": "", "vcn": "2"},
      {"source": "provider://tv.plex.provider.epg", "id": "free-1", "title": "Free", "thumb": "", "vcn": "1"}]}})json"};
    transport->routes["PUT /settings/favoriteChannels"] = {200, ""};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    CHECK(backend.can_favorite());

    auto guide = backend.guide(1767225600, 3 * 60 * 60);
    REQUIRE(guide.size() == 3);
    CHECK(guide[0].channel.favorite);
    // The other server has a channel with the same key. It is not a favorite of this server.
    CHECK_FALSE(guide[1].channel.favorite);
    CHECK_FALSE(guide[2].channel.favorite);

    CHECK(backend.set_favorite(guide[2].channel, true));
    const auto& put = transport->sent.back();
    CHECK(put.method == "PUT");
    CHECK(put.url == "https://epg.provider.plex.tv/settings/favoriteChannels");
    CHECK(put.has_header("X-Plex-Provider-Version: 5.1"));
    CHECK(put.has_header("X-Plex-Token: secret-token"));
    auto list = nlohmann::json::parse(transport->bodies.back());
    REQUIRE(list.size() == 4);
    CHECK(list[1]["source"] == "server://machine-2/tv.plex.providers.epg.cloud:3");
    CHECK(list[2]["id"] == "free-1");
    CHECK(list[3]["source"] == "server://machine-1/tv.plex.providers.epg.cloud:7");
    CHECK(list[3]["id"] == guide[2].channel.id);
    // The list keeps the number of the server, with its zeros.
    CHECK(list[3]["vcn"] == "009");
    // The guide keeps the new value.
    CHECK(backend.guide(1767225600, 3 * 60 * 60)[2].channel.favorite);

    CHECK_FALSE(backend.set_favorite(guide[0].channel, false));
    list = nlohmann::json::parse(transport->bodies.back());
    REQUIRE(list.size() == 2);
    CHECK(list[0]["id"] == "lineup1-chanB");
    CHECK(list[1]["id"] == "free-1");
}

TEST_CASE("the Plex recording settings have the padding of the first DVR and no disk")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, R"json({"MediaContainer": {"Dvr": [{"key": "7",
      "epgIdentifier": "tv.plex.providers.epg.cloud:7", "Setting": [
        {"id": "startOffsetMinutes", "value": "2"}, {"id": "endOffsetMinutes", "value": "5"},
        {"id": "recordPartials", "value": "true"}]}]}})json"};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    auto settings = backend.recording_settings();
    REQUIRE(settings.padding);
    CHECK(settings.padding->start_seconds == 120);
    CHECK(settings.padding->end_seconds == 300);
    CHECK_FALSE(settings.disk);
}

TEST_CASE("the Plex guide works when plex.tv does not give the favorites")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/grid"] = {200, kGrid};
    transport->routes["GET /"] = {200, R"({"MediaContainer": {"machineIdentifier": "machine-1"}})"};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    auto guide = backend.guide(1767225600, 3 * 60 * 60);
    REQUIRE(guide.size() == 3);
    CHECK_FALSE(guide[0].channel.favorite);
}

TEST_CASE("strip_leading_zeros removes only the zeros at the start of a number")
{
    CHECK(plex::strip_leading_zeros("002") == "2");
    CHECK(plex::strip_leading_zeros("004.1") == "4.1");
    CHECK(plex::strip_leading_zeros("010") == "10");
    CHECK(plex::strip_leading_zeros("2") == "2");
    CHECK(plex::strip_leading_zeros("100") == "100");
    CHECK(plex::strip_leading_zeros("000") == "0");
    CHECK(plex::strip_leading_zeros("00.1") == "0.1");
    CHECK(plex::strip_leading_zeros("0A") == "0A");
    CHECK(plex::strip_leading_zeros("") == "");
}

TEST_CASE("the Plex backend tunes a channel, reports the playback and stops the session")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    transport->routes["POST /livetv/dvrs/7/channels/lineup1-chanA/tune"] = {200, kTune};
    transport->routes["POST /:/timeline"] = {200, ""};
    transport->routes["GET /video/:/transcode/universal/stop"] = {200, ""};
    transport->routes["DELETE /media/grabbers/operations/lineup1-chanA-test-client"] = {200, ""};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);

    GuideChannelInfo channel;
    channel.id = "lineup1-chanA";
    channel.device_id = "7";
    auto stream = backend.open_channel(channel, StreamFormat::Original);
    REQUIRE(stream);
    CHECK(stream->needs_reports());
    CHECK(stream->request().url.find("path=%2Flivetv%2Fsessions%2Fsession-1") != std::string::npos);
    CHECK(stream->request().url.find("secret-token") == std::string::npos);

    // The tune request and the stream use the same playback session.
    const auto& tune = transport->sent.back();
    std::string session;
    for (const auto& header : tune.headers) {
        if (header.rfind("X-Plex-Session-Identifier: ", 0) == 0) {
            session = header.substr(27);
        }
    }
    REQUIRE(session.size() == 36);
    CHECK(stream->request().url.find("&session=" + session) != std::string::npos);

    stream->report(false, 10000);
    CHECK(transport->sent.back().url.find("/:/timeline?ratingKey=9001") != std::string::npos);
    CHECK(transport->sent.back().url.find("state=playing&time=10000") != std::string::npos);
    stream->report(true, 20000);
    CHECK(transport->sent.back().url.find("state=paused") != std::string::npos);

    size_t before = transport->sent.size();
    stream->stop();
    REQUIRE(transport->sent.size() == before + 3);
    CHECK(transport->sent[before].url.find("state=stopped") != std::string::npos);
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(stream->request().url.find("directStream=1") != std::string::npos);

    // Transcoded: the same tune, and the stream of the conversion.
    auto converted = backend.open_channel(channel, StreamFormat::Transcoded);
    CHECK(converted->request().url.find("directStream=0&directStreamAudio=0") != std::string::npos);
    CHECK(converted->request().url.find("videoCodec%3Dh264%26audioCodec%3Daac%29") != std::string::npos);

    channel.device_id = "99";
    CHECK_THROWS_AS(backend.open_channel(channel, StreamFormat::Original), plex::TuneError);
}

TEST_CASE("the Channels DVR backend gives the stream URL of the channel number")
{
    auto transport = std::make_shared<PlexTransport>();
    auto client = std::make_shared<channelsdvr::Client>("http://192.0.2.10:8089", transport);
    channelsdvr::Backend backend(client);
    CHECK(backend.server_type() == "channels");
    CHECK((backend.channels_dvr() == client));

    GuideChannelInfo channel;
    channel.number = "4.1";
    auto stream = backend.open_channel(channel, StreamFormat::Original);
    CHECK(stream->request().url == client->channel_stream_url("4.1"));
    CHECK(stream->request().headers.empty());
    CHECK_FALSE(stream->needs_reports());
    CHECK(transport->sent.empty());
}

namespace {

const char* kSections = R"json({"MediaContainer": {"size": 3, "Directory": [
  {"key": "1", "type": "movie", "title": "Films"},
  {"key": "2", "type": "show", "title": "Series"},
  {"key": "3", "type": "artist", "title": "Music"}]}})json";

// Two recorded episodes of one show, and one episode that is a file, not a recording.
const char* kSeriesEpisodes = R"json({"MediaContainer": {"size": 3, "totalSize": 3, "Metadata": [
  {"ratingKey": "501", "type": "episode", "title": "First Light", "grandparentTitle": "Example Show",
   "grandparentRatingKey": "500", "grandparentThumb": "/library/metadata/500/thumb/1",
   "thumb": "/library/metadata/501/thumb/1", "parentIndex": 3, "index": 7, "summary": "An episode.",
   "contentRating": "TV-PG", "duration": 3600000, "viewOffset": 600000, "addedAt": 1767225600,
   "originallyAvailableAt": "2026-01-01", "Genre": [{"tag": "Drama"}],
   "Media": [{"origin": "dvr", "mediaGrabStatus": "complete",
              "Part": [{"key": "/library/parts/601/1767225600/file.ts"}]}]},
  {"ratingKey": "502", "type": "episode", "title": "Example Show", "grandparentTitle": "Example Show",
   "grandparentRatingKey": "500", "thumb": "/library/metadata/502/thumb/1", "parentIndex": 3, "index": 8,
   "duration": 3600000, "viewCount": 1, "addedAt": 1767312000,
   "Media": [{"origin": "dvr", "mediaGrabStatus": "inprogress",
              "Part": [{"key": "/library/parts/602/1767312000/file.ts"}]}]},
  {"ratingKey": "503", "type": "episode", "title": "A File", "grandparentTitle": "Other Show",
   "grandparentRatingKey": "510", "duration": 1800000,
   "Media": [{"Part": [{"key": "/library/parts/603/1/file.mkv"}]}]}]}})json";

const char* kFilms = R"json({"MediaContainer": {"size": 1, "totalSize": 1, "Metadata": [
  {"ratingKey": "701", "type": "movie", "title": "Example Movie", "thumb": "/library/metadata/701/thumb/1",
   "art": "/library/metadata/701/art/1", "duration": 5400000, "addedAt": 1767398400,
   "Media": [{"origin": "dvr", "Part": [{"key": "/library/parts/801/1767398400/file.ts"}]}]}]}})json";

}  // namespace

TEST_CASE("the Plex backend lists only the DVR recordings of the show and movie libraries")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /library/sections"] = {200, kSections};
    transport->routes["GET /library/sections/1/all"] = {200, kFilms};
    transport->routes["GET /library/sections/2/all"] = {200, kSeriesEpisodes};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    auto recordings = backend.recordings();
    REQUIRE((recordings != nullptr));
    CHECK_FALSE(recordings->can_delete());

    auto list = recordings->list();
    // The music section gets no request.
    for (const auto& sent : transport->sent) {
        CHECK(sent.url.find("/library/sections/3") == std::string::npos);
        CHECK(sent.url.find("secret-token") == std::string::npos);
    }
    CHECK(transport->sent.at(1).url.find("/library/sections/1/all?type=1&") != std::string::npos);
    CHECK(transport->sent.at(2).url.find("/library/sections/2/all?type=4&") != std::string::npos);

    REQUIRE(list.shows.size() == 2);
    REQUIRE(list.episodes.size() == 3);

    const auto& films = list.shows[0];
    CHECK(films.id == "section/1");
    CHECK(films.name == "Films");
    CHECK(films.episode_count == 1);
    const auto& movie = list.episodes[0];
    CHECK(movie.show_id == "section/1");
    CHECK(movie.title == "Example Movie");
    CHECK(movie.episode_title.empty());
    CHECK(movie.image_url.find("url=%2Flibrary%2Fmetadata%2F701%2Fart%2F1") != std::string::npos);

    const auto& show = list.shows[1];
    CHECK(show.id == "500");
    CHECK(show.name == "Example Show");
    CHECK(show.episode_count == 2);
    CHECK(show.number_unwatched == 1);
    CHECK(show.last_recorded_at_ms == 1767312000000);
    CHECK(show.image_url ==
          "http://192.0.2.10:32400/photo/:/transcode?width=480&height=360&minSize=1&upscale=1"
          "&url=%2Flibrary%2Fmetadata%2F500%2Fthumb%2F1");

    const auto& first = list.episodes[1];
    CHECK(first.id == "501");
    CHECK(first.show_id == "500");
    CHECK(first.title == "Example Show");
    CHECK(first.episode_title == "First Light");
    CHECK(first.season_number == 3);
    CHECK(first.episode_number == 7);
    CHECK(first.duration == 3600);
    CHECK(first.playback_time == 600);
    CHECK_FALSE(first.watched);
    CHECK(first.completed);
    CHECK(first.genres == std::vector<std::string>{"Drama"});
    CHECK(first.created_at_ms == 1767225600000);
    CHECK(first.media_key == "/library/parts/601/1767225600/file.ts");

    const auto& second = list.episodes[2];
    CHECK(second.episode_title.empty());
    CHECK(second.watched);
    CHECK_FALSE(second.completed);

    auto stream = recordings->stream(first);
    CHECK(stream.url == "http://192.0.2.10:32400/library/parts/601/1767225600/file.ts");
    CHECK(stream.headers == std::vector<std::string>{"X-Plex-Token: secret-token"});
}

TEST_CASE("the Plex backend saves the position and the watch state of a recording")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /:/progress"] = {200, ""};
    transport->routes["GET /:/scrobble"] = {200, ""};
    transport->routes["GET /:/unscrobble"] = {200, ""};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    auto recordings = backend.recordings();

    recordings->set_position("501", 95, 3600);
    CHECK(transport->sent.back().url ==
          "http://192.0.2.10:32400/:/progress?key=501&identifier=com.plexapp.plugins.library&time=95000&state=stopped");
    recordings->set_watched("501", true);
    CHECK(transport->sent.back().url ==
          "http://192.0.2.10:32400/:/scrobble?key=501&identifier=com.plexapp.plugins.library");
    recordings->set_watched("501", false);
    CHECK(transport->sent.back().url ==
          "http://192.0.2.10:32400/:/unscrobble?key=501&identifier=com.plexapp.plugins.library");
}

TEST_CASE("the Plex backend deletes a recording only when the server allows media deletion")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /library/sections"] = {200, R"json({"MediaContainer": {"size": 0, "Directory": []}})json"};
    transport->routes["GET /"] = {200, R"json({"MediaContainer": {"friendlyName": "Test Server"}})json"};
    transport->routes["DELETE /library/metadata/501"] = {200, ""};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    auto recordings = backend.recordings();

    // The setting is off: the server root has no allowMediaDeletion.
    recordings->list();
    CHECK_FALSE(recordings->can_delete());

    transport->routes["GET /"] = {200, R"json({"MediaContainer": {"friendlyName": "Test Server",
        "allowMediaDeletion": true}})json"};
    recordings->list();
    CHECK(recordings->can_delete());
    recordings->delete_recording("501");
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(transport->sent.back().url.find("/library/metadata/501") != std::string::npos);
    CHECK(transport->sent.back().url.find("secret-token") == std::string::npos);
}

TEST_CASE("the Channels DVR backend gives the recordings of the DVR")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["PUT /dvr/files/42/unwatch"] = {200, "{}"};
    transport->routes["PUT /dvr/files/42/playback_time/0"] = {200, "{}"};
    auto client = std::make_shared<channelsdvr::Client>("http://192.0.2.10:8089", transport);
    channelsdvr::Backend backend(client);
    auto recordings = backend.recordings();
    REQUIRE((recordings != nullptr));
    CHECK(recordings->can_delete());

    Episode episode;
    episode.id = "42";
    CHECK(recordings->stream(episode).url == client->recording_stream_url("42"));

    recordings->set_watched("42", false);
    REQUIRE(transport->sent.size() == 2);
    CHECK(transport->sent[0].url == "http://192.0.2.10:8089/dvr/files/42/unwatch");
    CHECK(transport->sent[1].url == "http://192.0.2.10:8089/dvr/files/42/playback_time/0");
}

// A scheduled episode of a series on channel C, a movie with an error, a complete recording, an
// operation without metadata and a news episode that records now. The app shows three of them.
const char* kScheduled = R"json({"MediaContainer": {"size": 5, "MediaGrabOperation": [
  {"mediaSubscriptionID": 20, "mediaIndex": 0, "key": "/media/grabbers/operations/op-1", "status": "scheduled",
   "Conflicts": {"MediaGrabOperation": [{"key": "/media/grabbers/operations/op-9"}]},
   "Metadata": {"type": "episode", "title": "The Pilot", "grandparentTitle": "Example Show",
     "guid": "plex://episode/e1", "grandparentGuid": "plex://show/s1", "grandparentSubscriptionID": "20",
     "parentIndex": 2, "index": 5, "summary": "A summary.",
     "Genre": [{"tag": "Comedy"}, {"tag": "Comedy"}],
     "Image": [{"type": "background", "url": "https://images.example/art.jpg"}],
     "Media": [{"channelIdentifier": "lineup1-chanC", "channelVcn": "009", "channelCallSign": "WCCC",
                "beginsAt": 1767232800, "endsAt": 1767234600},
               {"channelIdentifier": "lineup1-chanD", "channelVcn": "9.1", "channelCallSign": "WCCCDT",
                "beginsAt": 1767232800, "endsAt": 1767234600},
               {"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "channelCallSign": "WAAA",
                "beginsAt": 1767319200, "endsAt": 1767321000}]}},
  {"mediaSubscriptionID": 22, "mediaIndex": 0, "key": "/media/grabbers/operations/op-2", "status": "error",
   "error": "No tuner is free",
   "Metadata": {"type": "movie", "title": "Example Movie", "guid": "plex://movie/m1", "thumb": "/library/m1/thumb",
     "Media": [{"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "channelCallSign": "WAAA",
                "beginsAt": 1767225600, "endsAt": 1767229200}]}},
  {"mediaSubscriptionID": 23, "key": "/media/grabbers/operations/op-3", "status": "complete",
   "Metadata": {"type": "movie", "title": "Old Movie",
     "Media": [{"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "beginsAt": 1767200000, "endsAt": 1767203600}]}},
  {"mediaSubscriptionID": 24, "key": "/media/grabbers/operations/op-4", "status": "scheduled"},
  {"mediaSubscriptionID": 25, "key": "/media/grabbers/operations/op-5", "status": "inprogress",
   "Metadata": {"type": "episode", "title": "December 17", "grandparentTitle": "Example News",
     "parentIndex": 2026, "index": 1217,
     "Media": [{"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "beginsAt": 1767229200, "endsAt": 1767231000}]}}]}})json";

TEST_CASE("the Plex backend lists the scheduled recordings with the channel numbers of the guide")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /media/subscriptions/scheduled"] = {200, kScheduled};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);

    auto jobs = backend.scheduled_recordings();
    REQUIRE(jobs.size() == 3);
    CHECK(transport->sent.at(0).url.find("secret-token") == std::string::npos);

    const auto& episode = jobs[0];
    CHECK(episode.id == "/media/grabbers/operations/op-1");
    CHECK(episode.rule_id == "20");
    CHECK(episode.channel_id == "lineup1-chanC");
    CHECK(episode.channel_name == "WCCC");
    CHECK(episode.time == 1767232800);
    CHECK(episode.duration == 1800);
    CHECK_FALSE(episode.failed);
    REQUIRE(episode.airing);
    CHECK(episode.airing->title == "Example Show");
    CHECK(episode.airing->episode_title == "The Pilot");
    CHECK(episode.airing->image == "https://images.example/art.jpg");
    CHECK(episode.airing->genres == std::vector<std::string>{"Comedy"});
    // The guide airings keep the number of the server. The app shows the number without zeros.
    CHECK(episode.channels == std::vector<std::string>{"009", "9.1"});
    CHECK(episode.airing->channel == "9");

    Airing guide_airing;
    guide_airing.channel = "009";
    guide_airing.time = 1767232800;
    CHECK(episode.records(guide_airing));
    CHECK(episode.records(guide_airing, "lineup1-chanC"));
    CHECK_FALSE(episode.records(guide_airing, "other-lineup"));
    CHECK(episode.records(guide_airing, "lineup1-chanD"));
    // The other channel of the station also shows the recording. A rerun at another time does not.
    guide_airing.channel = "9.1";
    CHECK(episode.records(guide_airing));
    guide_airing.channel = "4.1";
    guide_airing.time = 1767319200;
    CHECK_FALSE(episode.records(guide_airing));

    // The grab of the episode has a conflict with another grab.
    CHECK(episode.conflict);
    CHECK(jobs[1].error == "No tuner is free");
    CHECK_FALSE(jobs[1].conflict);

    const auto& movie = jobs[1];
    CHECK(movie.failed);
    CHECK(movie.rule_id.empty());
    CHECK(movie.subscription_id == "22");
    REQUIRE(movie.airing);
    CHECK(movie.airing->image.find("http://192.0.2.10:32400/photo/:/transcode?") == 0);

    // A year as the season gives no numbers.
    const auto& news = jobs[2];
    REQUIRE(news.airing);
    CHECK(news.airing->title == "Example News");
    CHECK_FALSE(news.airing->season_number);
    CHECK_FALSE(news.airing->episode_number);
}

TEST_CASE("the Plex backend tunes the channel of a scheduled recording without the DVR key")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    transport->routes["POST /livetv/dvrs/7/channels/lineup1-chanA/tune"] = {200, kTune};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);

    GuideChannelInfo channel;
    channel.id = "lineup1-chanA";
    auto stream = backend.open_channel(channel, StreamFormat::Original);
    REQUIRE(stream);
    CHECK(transport->sent.back().url.find("/livetv/dvrs/7/channels/lineup1-chanA/tune") != std::string::npos);

    channel.id = "lineup1-unknown";
    CHECK_THROWS_AS(backend.open_channel(channel, StreamFormat::Original), plex::TuneError);
}

// The template of an episode: one subscription for the episode and one for the show.
const char* kTemplate = R"json({"MediaContainer": {"size": 1, "SubscriptionTemplate": [{"MediaSubscription": [
  {"type": 4, "title": "This Episode", "targetLibrarySectionID": 5, "targetSectionLocationID": 4,
   "parameters": "hints%5Bguid%5D=plex%3A%2F%2Fepisode%2Fe1&params%5BairingTimes%5D=1767232800",
   "Setting": [{"id": "oneShot", "value": "true"}, {"id": "startOffsetMinutes", "value": "0"}]},
  {"type": 2, "title": "All Episodes", "targetLibrarySectionID": 5, "targetSectionLocationID": 4,
   "parameters": "hints%5Bguid%5D=plex%3A%2F%2Fshow%2Fs1",
   "Setting": [{"id": "oneShot", "value": "false"}, {"id": "onlyNewAirings", "value": "1"}]}]}]}})json";

const char* kOneShotScheduled = R"json({"MediaContainer": {"size": 1, "MediaGrabOperation": [
  {"mediaSubscriptionID": 30, "mediaIndex": 0, "key": "/media/grabbers/operations/op-9", "status": "scheduled",
   "Metadata": {"type": "episode", "title": "The Pilot", "grandparentTitle": "Example Show",
     "guid": "plex://episode/e1", "grandparentSubscriptionID": "20",
     "Media": [{"channelIdentifier": "lineup1-chanC", "channelVcn": "9.1", "beginsAt": 1767232800, "endsAt": 1767234600}]}}]}})json";

TEST_CASE("the Plex backend records one airing with the template and cancels its subscription")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /media/subscriptions/template"] = {200, kTemplate};
    transport->routes["POST /media/subscriptions"] = {200, R"json({"MediaContainer": {"size": 1,
        "MediaSubscription": [{"key": "30", "type": 4, "title": "This Episode"}]}})json"};
    transport->routes["GET /media/subscriptions/scheduled"] = {200, kOneShotScheduled};
    transport->routes["DELETE /media/subscriptions/30"] = {200, ""};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);
    CHECK(backend.can_record());

    Airing airing;
    airing.program_id = "plex://episode/e1";
    airing.channel = "9.1";
    airing.time = 1767232800;
    auto job = backend.record_airing(airing, GuideChannelInfo());
    CHECK(transport->sent.at(0).url.find("/media/subscriptions/template?guid=plex%3A%2F%2Fepisode%2Fe1") !=
          std::string::npos);
    const auto& create = transport->sent.at(1);
    CHECK(create.method == "POST");
    // The settings, the library and the parameters of the episode (not of the show), as in Plex
    // Web. The server refuses targetSectionLocationID.
    CHECK(create.url.find("/media/subscriptions?prefs%5BoneShot%5D=true&prefs%5BstartOffsetMinutes%5D=0&"
                          "targetLibrarySectionID=5&includeGrabs=1&hints%5Bguid%5D=plex%3A%2F%2Fepisode%2Fe1&"
                          "params%5BairingTimes%5D=1767232800&type=4") != std::string::npos);
    CHECK(create.url.find("targetSectionLocationID") == std::string::npos);
    CHECK(create.url.find("secret-token") == std::string::npos);

    // The show also has a series subscription, but this job has its own.
    CHECK(job.subscription_id == "30");
    CHECK(job.rule_id.empty());

    backend.cancel_recording(job);
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(transport->sent.back().url.find("/media/subscriptions/30") != std::string::npos);

    // A job of a series cannot be cancelled here.
    RecordingJob series;
    series.rule_id = "20";
    series.subscription_id = "20";
    CHECK_THROWS_AS(backend.cancel_recording(series), std::logic_error);
}

TEST_CASE("the Plex backend records all episodes of a show and cancels the subscription")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /media/subscriptions/template"] = {200, kTemplate};
    transport->routes["POST /media/subscriptions"] = {200, R"json({"MediaContainer": {"size": 1,
        "MediaSubscription": [{"key": "40", "type": 2, "title": "All Episodes"}]}})json"};
    // In the list, the show is one object, and the subscription has no settings.
    transport->routes["GET /media/subscriptions"] = {200, R"json({"MediaContainer": {"size": 2, "MediaSubscription": [
      {"key": "41", "type": 2, "title": "All Episodes", "Directory": {"guid": "plex://show/other", "title": "Other Show"}},
      {"key": "40", "type": 2, "title": "All Episodes", "airingsType": "New and Repeat Airings",
       "Directory": {"guid": "plex://show/s1", "title": "Example Show"}}]}})json"};
    transport->routes["GET /media/subscriptions/40"] = {200, R"json({"MediaContainer": {"size": 1, "MediaSubscription": [
      {"key": "40", "type": 2, "Setting": [{"id": "onlyNewAirings", "value": "0"}]}]}})json"};
    transport->routes["DELETE /media/subscriptions/40"] = {200, ""};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);

    Airing airing;
    airing.program_id = "plex://episode/e1";
    airing.series_id = "plex://show/s1";
    CHECK(backend.can_record_series(airing));
    CHECK_FALSE(backend.can_skip());

    auto rule = backend.record_series(airing, GuideChannelInfo(), false);
    const auto& create = transport->sent.at(1);
    CHECK(create.method == "POST");
    // The show subscription of the template, with "New and Repeat Airings".
    CHECK(create.url.find("/media/subscriptions?prefs%5BoneShot%5D=false&prefs%5BonlyNewAirings%5D=0&"
                          "targetLibrarySectionID=5&includeGrabs=1&hints%5Bguid%5D=plex%3A%2F%2Fshow%2Fs1&type=2") !=
          std::string::npos);
    CHECK(rule.id == "40");
    CHECK(rule.name == "Example Show");
    CHECK_FALSE(rule.new_only);

    backend.cancel_series(rule);
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(transport->sent.back().url.find("/media/subscriptions/40") != std::string::npos);

    // A program without a show has no series recording.
    Airing movie;
    movie.program_id = "plex://movie/m1";
    CHECK_FALSE(backend.can_record_series(movie));
    CHECK_FALSE(backend.series_recording(movie).has_value());
}

TEST_CASE("the Plex backend searches the episode and movie hubs on the channels that can tune")
{
    auto transport = std::make_shared<PlexTransport>();
    transport->routes["GET /livetv/dvrs"] = {200, kDvrs};
    transport->routes["GET /tv.plex.providers.epg.cloud:7/lineups/dvr/channels"] = {200, kChannels};
    // 4102444800 is 2100-01-01: the airings have not ended.
    transport->routes["GET /tv.plex.providers.epg.cloud:7/hubs/search"] = {200, R"json({"MediaContainer": {"Hub": [
      {"type": "show", "Metadata": [{"type": "show", "title": "World News Today"}]},
      {"type": "episode", "Metadata": [
        {"type": "episode", "title": "Monday", "grandparentTitle": "World News Today",
         "Media": [{"channelIdentifier": "lineup1-chanB", "channelVcn": "4.2", "beginsAt": 4102444800, "endsAt": 4102446600},
                   {"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "beginsAt": 4102444800, "endsAt": 4102446600},
                   {"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "beginsAt": 1000000000, "endsAt": 1000001800}]}]},
      {"type": "movie", "Metadata": [
        {"type": "movie", "title": "News Movie", "year": 1999,
         "Media": [{"channelIdentifier": "lineup1-chanA", "channelVcn": "4.1", "beginsAt": 4102531200, "endsAt": 4102538400}]}]}]}})json"};
    auto client = std::make_shared<plex::Client>("http://192.0.2.10:32400", "secret-token", client_info(), transport);
    plex::Backend backend(client);

    auto results = backend.search_guide("news");
    CHECK(transport->sent.back().url.find("/hubs/search?query=news&limit=100") != std::string::npos);
    REQUIRE(results.size() == 2);
    CHECK(results[0].channel.id == "lineup1-chanA");
    CHECK(results[0].airing.title == "World News Today");
    CHECK(results[0].airing.episode_title == "Monday");
    CHECK(results[0].airing.channel == "4.1");
    CHECK(results[1].airing.title == "News Movie");
}
