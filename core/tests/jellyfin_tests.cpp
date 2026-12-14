// Tests of the Jellyfin client. The responses are made-up data in the format of Jellyfin 12.4.
// They contain no real server, account or station.

#include <doctest/doctest.h>

#include <map>

#include <nlohmann/json.hpp>

#include "twinlead/jellyfin/backend.hpp"
#include "twinlead/jellyfin/client.hpp"

using namespace twinlead;

namespace {

struct Sent {
    std::string method;
    std::string url;
    std::vector<std::string> headers;
    std::string body;

    std::string header(const std::string& name) const
    {
        for (const auto& line : headers) {
            if (line.rfind(name + ": ", 0) == 0) {
                return line.substr(name.size() + 2);
            }
        }
        return "";
    }
};

// Answers each known "<method> <path>" with a body, and all other requests with 404. The path
// does not include the query.
class JellyfinTransport : public HttpTransport {
public:
    std::map<std::string, HttpResponse> routes;
    std::vector<Sent> sent;

    HttpResponse get(const std::string& url) override { return send_with_headers("GET", url, {}); }
    HttpResponse send(const std::string& method, const std::string& url, const std::string& body) override
    {
        return send_with_headers(method, url, {}, body);
    }
    HttpResponse send_with_headers(const std::string& method, const std::string& url,
                                   const std::vector<std::string>& headers, const std::string& body = "") override
    {
        sent.push_back({method, url, headers, body});
        auto path = url.substr(url.find('/', url.find("://") + 3));
        path = path.substr(0, path.find('?'));
        auto route = routes.find(method + " " + path);
        return route == routes.end() ? HttpResponse{404, "Not Found"} : route->second;
    }

    const Sent* find(const std::string& method, const std::string& path) const
    {
        for (const auto& request : sent) {
            if (request.method == method && request.url.find(path) != std::string::npos) {
                return &request;
            }
        }
        return nullptr;
    }
};

jellyfin::ClientInfo client_info()
{
    jellyfin::ClientInfo info;
    info.device = "Test Device";
    info.device_id = "test-device";
    info.version = "1.0.0";
    return info;
}

const char* kChannels = R"json({"TotalRecordCount": 3, "Items": [
  {"Id": "chan-a", "Name": "WAAA", "ChannelNumber": "4", "Type": "TvChannel",
   "ImageTags": {"Primary": "tag-a"}, "UserData": {"IsFavorite": true}},
  {"Id": "chan-b", "Name": "Network B", "ChannelNumber": "4.1", "Type": "TvChannel", "ImageTags": {}},
  {"Id": "chan-c", "Name": "Network C", "Number": "9.1", "Type": "TvChannel"}]})json";

// 2026-01-01 00:00 UTC is 1767225600.
const char* kPrograms = R"json({"TotalRecordCount": 4, "Items": [
  {"Id": "prog-1", "ChannelId": "chan-a", "Name": "Example Show", "EpisodeTitle": "The Pilot",
   "Overview": "An example episode.", "StartDate": "2026-01-01T00:00:00.0000000Z",
   "EndDate": "2026-01-01T00:30:00.0000000Z", "ParentIndexNumber": 2, "IndexNumber": 5,
   "OfficialRating": "TV-PG", "IsSeries": true, "Genres": ["Comedy"], "ImageTags": {"Primary": "tag-p1"}},
  {"Id": "prog-2", "ChannelId": "chan-a", "Name": "Evening News", "EpisodeTitle": "Evening News",
   "StartDate": "2026-01-01T00:30:00.0000000Z", "EndDate": "2026-01-01T01:00:00.0000000Z",
   "ParentIndexNumber": 2026, "IndexNumber": 101, "IsNews": true, "IsLive": true, "IsSeries": true},
  {"Id": "prog-3", "ChannelId": "chan-b", "Name": "Example Movie", "ProductionYear": 1965,
   "StartDate": "2026-01-01T00:00:00.0000000Z", "EndDate": "2026-01-01T02:00:00.0000000Z",
   "IsMovie": true, "Genres": ["Drama"]},
  {"Id": "prog-4", "ChannelId": "chan-b", "Name": "No End Time", "StartDate": "2026-01-01T02:00:00.0000000Z"}]})json";

const char* kPlaybackInfo = R"json({"PlaySessionId": "play-1", "MediaSources": [{
  "Id": "source-1", "LiveStreamId": "live-1", "Protocol": "Http", "Container": "ts",
  "SupportsDirectStream": true, "IsInfiniteStream": true, "RequiresClosing": true,
  "MediaStreams": [{"Type": "Video", "Codec": "mpeg2video"}, {"Type": "Audio", "Codec": "ac3"}]}]})json";

std::shared_ptr<JellyfinTransport> guide_transport()
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Channels"] = {200, kChannels};
    transport->routes["POST /LiveTv/Programs"] = {200, kPrograms};
    return transport;
}

}  // namespace

TEST_CASE("parse_utc_time reads the time format of Jellyfin")
{
    CHECK(jellyfin::parse_utc_time("2026-01-01T00:00:00.0000000Z") == 1767225600);
    CHECK(jellyfin::parse_utc_time("2026-01-01T01:02:03Z") == 1767225600 + 3723);
    CHECK(jellyfin::parse_utc_time("1970-01-01T00:00:00Z") == 0);
    CHECK(jellyfin::parse_utc_time("2024-02-29T12:00:00Z") == 1709208000);
    CHECK(jellyfin::parse_utc_time("") == 0);
    CHECK(jellyfin::parse_utc_time("not a date") == 0);
}

TEST_CASE("normalize_server_url uses the Jellyfin port")
{
    CHECK(jellyfin::normalize_server_url("192.0.2.10") == "http://192.0.2.10:8096");
    CHECK(jellyfin::normalize_server_url(" jellyfin.local:9000/ ") == "http://jellyfin.local:9000");
    CHECK(jellyfin::normalize_server_url("https://media.example.com") == "https://media.example.com");
    CHECK(jellyfin::normalize_server_url("") == "");
}

TEST_CASE("the client identifies itself, and sends the token only after the sign-in")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /System/Info/Public"] = {
        200, R"({"ServerName": "Example", "Version": "12.4.0", "ProductName": "Jellyfin Server", "Id": "server-1"})"};
    jellyfin::Client anonymous("http://192.0.2.10:8096/", client_info(), "", "", transport);
    auto info = anonymous.public_info();
    CHECK(info.name == "Example");
    CHECK(info.id == "server-1");
    CHECK(info.is_jellyfin());
    CHECK(transport->sent.back().url == "http://192.0.2.10:8096/System/Info/Public");
    auto header = transport->sent.back().header("Authorization");
    CHECK(header == R"(MediaBrowser Client="Twinlead", Device="Test Device", DeviceId="test-device", Version="1.0.0")");

    jellyfin::Client signedIn("http://192.0.2.10:8096", client_info(), "secret-token", "user-1", transport);
    signedIn.public_info();
    CHECK(transport->sent.back().header("Authorization").find(R"(Token="secret-token")") != std::string::npos);
}

TEST_CASE("Quick Connect gives a code, waits for the approval and gets the token")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /QuickConnect/Enabled"] = {200, "true"};
    transport->routes["POST /QuickConnect/Initiate"] = {200, R"({"Code": "123456", "Secret": "qc-secret"})"};
    transport->routes["GET /QuickConnect/Connect"] = {200, R"({"Authenticated": false})"};
    transport->routes["POST /Users/AuthenticateWithQuickConnect"] = {
        200, R"({"AccessToken": "new-token", "User": {"Id": "user-1", "Name": "Example User"}})"};
    jellyfin::Client client("http://192.0.2.10:8096", client_info(), "", "", transport);

    CHECK(client.quick_connect_enabled());
    auto request = client.initiate_quick_connect();
    CHECK(request.code == "123456");
    CHECK_FALSE(client.quick_connect_ready(request.secret));
    CHECK(transport->sent.back().url.find("secret=qc-secret") != std::string::npos);

    transport->routes["GET /QuickConnect/Connect"] = {200, R"({"Authenticated": true})"};
    CHECK(client.quick_connect_ready(request.secret));
    auto session = client.authenticate_quick_connect(request.secret);
    CHECK(session.token == "new-token");
    CHECK(session.user_id == "user-1");
    CHECK(session.user_name == "Example User");
    CHECK(nlohmann::json::parse(transport->sent.back().body)["Secret"] == "qc-secret");

    // An expired request gives 404. The error does not show the secret, which is in the query.
    transport->routes.erase("GET /QuickConnect/Connect");
    try {
        client.quick_connect_ready(request.secret);
        FAIL("no error");
    } catch (const ApiError& error) {
        CHECK(error.status() == 404);
        CHECK(std::string(error.what()).find("qc-secret") == std::string::npos);
    }
}

TEST_CASE("the password sign-in sends the name and the password")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["POST /Users/AuthenticateByName"] = {
        200, R"({"AccessToken": "new-token", "User": {"Id": "user-1", "Name": "Example User"}})"};
    jellyfin::Client client("http://192.0.2.10:8096", client_info(), "", "", transport);
    auto session = client.authenticate("Example User", "example-password");
    CHECK(session.token == "new-token");
    auto body = nlohmann::json::parse(transport->sent.back().body);
    CHECK(body["Username"] == "Example User");
    CHECK(body["Pw"] == "example-password");

    transport->routes["POST /Users/AuthenticateByName"] = {401, "Error processing request."};
    CHECK_THROWS_AS(client.authenticate("Example User", "wrong"), ApiError);
}

TEST_CASE("live TV is on only when the server allows it for the user")
{
    auto transport = std::make_shared<JellyfinTransport>();
    jellyfin::Client client("http://192.0.2.10:8096", client_info(), "secret-token", "user-1", transport);
    transport->routes["GET /LiveTv/Info"] = {200, R"({"IsEnabled": true, "EnabledUsers": ["user-1"]})"};
    CHECK(client.live_tv_enabled());
    transport->routes["GET /LiveTv/Info"] = {200, R"({"IsEnabled": true, "EnabledUsers": ["user-2"]})"};
    CHECK_FALSE(client.live_tv_enabled());
    transport->routes["GET /LiveTv/Info"] = {200, R"({"IsEnabled": false, "EnabledUsers": []})"};
    CHECK_FALSE(client.live_tv_enabled());
}

TEST_CASE("the channels have their numbers, logos and favorites")
{
    auto transport = guide_transport();
    jellyfin::Client client("http://192.0.2.10:8096", client_info(), "secret-token", "user-1", transport);
    auto channels = client.channels();
    REQUIRE(channels.size() == 3);
    CHECK(channels[0].id == "chan-a");
    CHECK(channels[0].number == "4");
    CHECK(channels[0].name == "WAAA");
    CHECK(channels[0].image == "http://192.0.2.10:8096/Items/chan-a/Images/Primary?tag=tag-a");
    CHECK(channels[0].favorite);
    CHECK(channels[1].image.empty());
    CHECK_FALSE(channels[1].favorite);
    // An older server sends "Number" without "ChannelNumber".
    CHECK(channels[2].number == "9.1");
    CHECK(transport->sent.back().url.find("UserId=user-1") != std::string::npos);
}

TEST_CASE("the programs become airings with the categories of the guide filters")
{
    auto transport = guide_transport();
    jellyfin::Client client("http://192.0.2.10:8096", client_info(), "secret-token", "user-1", transport);
    auto programs = client.programs(1767225600, 3 * 60 * 60, {{"chan-a", "4"}, {"chan-b", "4.1"}});

    auto request = nlohmann::json::parse(transport->sent.back().body);
    CHECK(request["MinEndDate"] == "2026-01-01T00:00:00Z");
    CHECK(request["MaxStartDate"] == "2026-01-01T03:00:00Z");
    CHECK(request["UserId"] == "user-1");

    REQUIRE(programs["chan-a"].size() == 2);
    const auto& show = programs["chan-a"][0];
    CHECK(show.channel == "4");
    CHECK(show.time == 1767225600);
    CHECK(show.duration == 1800);
    CHECK(show.title == "Example Show");
    CHECK(show.episode_title == "The Pilot");
    CHECK(show.summary == "An example episode.");
    CHECK((show.season_number == 2));
    CHECK((show.episode_number == 5));
    CHECK(show.content_rating == "TV-PG");
    CHECK(show.image == "http://192.0.2.10:8096/Items/prog-1/Images/Primary?tag=tag-p1");
    CHECK((show.genres == std::vector<std::string>{"Comedy"}));

    const auto& news = programs["chan-a"][1];
    // The episode title is the name of the show, and the season is a year.
    CHECK(news.episode_title.empty());
    CHECK_FALSE(news.season_number.has_value());
    CHECK_FALSE(news.episode_number.has_value());
    CHECK((news.genres == std::vector<std::string>{"News"}));
    CHECK((news.tags == std::vector<std::string>{"Live"}));

    // The program with no end time is not in the result.
    REQUIRE(programs["chan-b"].size() == 1);
    const auto& movie = programs["chan-b"][0];
    CHECK((movie.categories == std::vector<std::string>{"Movie"}));
    CHECK((movie.release_year == 1965));
    CHECK(movie.movie_id == "prog-3");
}

TEST_CASE("the Jellyfin backend shows each channel with its airings and keeps the channels")
{
    auto transport = guide_transport();
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    CHECK(backend.server_type() == "jellyfin");
    CHECK((backend.channels_dvr() == nullptr));

    auto guide = backend.guide(1767225600, 3 * 60 * 60);
    REQUIRE(guide.size() == 3);
    CHECK(guide[0].airings.size() == 2);
    CHECK(guide[1].airings.size() == 1);
    // Channel C has no airing, but it is in the guide.
    CHECK(guide[2].channel.id == "chan-c");
    CHECK(guide[2].airings.empty());

    size_t before = transport->sent.size();
    backend.guide(1767225600 + 3 * 60 * 60, 3 * 60 * 60);
    REQUIRE(transport->sent.size() == before + 1);
    CHECK(transport->sent.back().url.find("/LiveTv/Programs") != std::string::npos);
}

TEST_CASE("the Jellyfin backend opens a channel, reports the playback and closes the stream")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["POST /Items/chan-a/PlaybackInfo"] = {200, kPlaybackInfo};
    transport->routes["POST /Sessions/Playing"] = {204, ""};
    transport->routes["POST /Sessions/Playing/Progress"] = {204, ""};
    transport->routes["POST /Sessions/Playing/Stopped"] = {204, ""};
    transport->routes["POST /LiveStreams/Close"] = {204, ""};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);

    GuideChannelInfo channel;
    channel.id = "chan-a";
    channel.number = "4";
    auto stream = backend.open_channel(channel);
    auto open = nlohmann::json::parse(transport->find("POST", "/PlaybackInfo")->body);
    CHECK(open["AutoOpenLiveStream"] == true);
    CHECK(open["UserId"] == "user-1");

    const auto& request = stream->request();
    CHECK(request.url ==
          "http://192.0.2.10:8096/Videos/chan-a/stream?static=true&container=ts&mediaSourceId=source-1"
          "&liveStreamId=live-1&playSessionId=play-1");
    CHECK(request.url.find("secret-token") == std::string::npos);
    REQUIRE(request.headers.size() == 1);
    CHECK(request.headers[0].find(R"(Token="secret-token")") != std::string::npos);
    CHECK(request.buffer_seconds == 0);
    CHECK(stream->needs_reports());

    stream->report(false, 0);
    stream->report(true, 10000);
    stream->stop();

    REQUIRE(transport->sent.size() == 5);
    CHECK(transport->sent[1].url == "http://192.0.2.10:8096/Sessions/Playing");
    auto started = nlohmann::json::parse(transport->sent[1].body);
    CHECK(started["LiveStreamId"] == "live-1");
    CHECK(started["PlaySessionId"] == "play-1");
    CHECK(transport->sent[2].url == "http://192.0.2.10:8096/Sessions/Playing/Progress");
    auto progress = nlohmann::json::parse(transport->sent[2].body);
    CHECK(progress["IsPaused"] == true);
    CHECK(progress["PositionTicks"] == 100000000);
    CHECK(transport->sent[3].url == "http://192.0.2.10:8096/Sessions/Playing/Stopped");
    CHECK(transport->sent[4].url == "http://192.0.2.10:8096/LiveStreams/Close?liveStreamId=live-1");
}

TEST_CASE("the stream closes also when the stop report fails, and a refused channel throws")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["POST /Items/chan-a/PlaybackInfo"] = {200, kPlaybackInfo};
    transport->routes["POST /LiveStreams/Close"] = {204, ""};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    auto session = client->open("chan-a");
    CHECK(session.video_codec == "mpeg2video");
    CHECK(session.audio_codec == "ac3");
    CHECK_THROWS_AS(client->close(session), ApiError);
    CHECK(transport->sent.back().url.find("/LiveStreams/Close") != std::string::npos);

    transport->routes["POST /Items/chan-a/PlaybackInfo"] = {200, R"({"ErrorCode": "NoCompatibleStream"})"};
    CHECK_THROWS_AS(client->open("chan-a"), jellyfin::TuneError);
}
