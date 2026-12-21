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
    CHECK(header == R"(MediaBrowser Client="twinlead", Device="Test Device", DeviceId="test-device", Version="1.0.0")");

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

TEST_CASE("the Jellyfin backend changes the favorite of a channel and keeps it in the guide")
{
    auto transport = guide_transport();
    transport->routes["POST /UserFavoriteItems/chan-b"] = {200, R"({"IsFavorite": true, "Played": false})"};
    transport->routes["DELETE /UserFavoriteItems/chan-a"] = {200, R"({"IsFavorite": false, "Played": false})"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    CHECK(backend.can_favorite());

    auto guide = backend.guide(1767225600, 3 * 60 * 60);
    REQUIRE(guide.size() == 3);
    CHECK(guide[0].channel.favorite);
    CHECK_FALSE(guide[1].channel.favorite);

    CHECK(backend.set_favorite(guide[1].channel, true));
    CHECK(transport->sent.back().url == "http://192.0.2.10:8096/UserFavoriteItems/chan-b?userId=user-1");
    CHECK_FALSE(backend.set_favorite(guide[0].channel, false));
    CHECK(transport->sent.back().method == "DELETE");

    auto again = backend.guide(1767225600, 3 * 60 * 60);
    CHECK_FALSE(again[0].channel.favorite);
    CHECK(again[1].channel.favorite);
}

TEST_CASE("the Jellyfin recording settings have the default padding and the free space of the recordings")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Timers/Defaults"] = {200, R"({"PrePaddingSeconds": 60, "PostPaddingSeconds": 300})"};
    transport->routes["GET /LiveTv/Recordings/Folders"] = {200, R"({"Items": [{"Id": "lib-rec", "Name": "Recordings"}]})"};
    transport->routes["GET /System/Info/Storage"] = {200, R"json({"Libraries": [
      {"Id": "lib-movies", "Name": "Movies", "Folders": [{"FreeSpace": 5, "UsedSpace": 5}]},
      {"Id": "lib-rec", "Name": "Recordings", "Folders": [
        {"FreeSpace": -1, "UsedSpace": -1}, {"FreeSpace": 400, "UsedSpace": 600}]}]})json"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    auto settings = backend.recording_settings();
    REQUIRE(settings.padding);
    CHECK(settings.padding->start_seconds == 60);
    CHECK(settings.padding->end_seconds == 300);
    REQUIRE(settings.disk);
    CHECK(settings.disk->free == 400);
    CHECK(settings.disk->total == 1000);

    // A user that is not an administrator cannot read the storage.
    transport->routes["GET /System/Info/Storage"] = {403, ""};
    settings = backend.recording_settings();
    CHECK(settings.padding);
    CHECK_FALSE(settings.disk);
}

TEST_CASE("without a recordings library, the Jellyfin free space comes from the recording path")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Timers/Defaults"] = {200, R"({"PrePaddingSeconds": 0, "PostPaddingSeconds": 0})"};
    transport->routes["GET /LiveTv/Recordings/Folders"] = {200, R"({"Items": []})"};
    transport->routes["GET /System/Info/Storage"] = {200, R"json({
      "ProgramDataFolder": {"Path": "/srv/jellyfin", "FreeSpace": 30, "UsedSpace": 70},
      "Libraries": [
        {"Id": "lib-media", "Name": "Media", "Folders": [{"Path": "/media", "FreeSpace": 100, "UsedSpace": 900}]},
        {"Id": "lib-tv", "Name": "TV", "Folders": [{"Path": "/media/tv", "FreeSpace": 200, "UsedSpace": 800}]}]})json"};
    transport->routes["GET /System/Configuration/livetv"] = {200, R"({"RecordingPath": "/media/tv/recordings/"})"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    // The folder with the longest path that has the recording path.
    auto settings = backend.recording_settings();
    REQUIRE(settings.disk);
    CHECK(settings.disk->free == 200);
    CHECK(settings.disk->total == 1000);

    // Without a recording path, the server records into its program data folder.
    transport->routes["GET /System/Configuration/livetv"] = {200, R"({"RecordingPath": ""})"};
    settings = backend.recording_settings();
    REQUIRE(settings.disk);
    CHECK(settings.disk->free == 30);
    CHECK(settings.disk->total == 100);

    // A path that no folder has gives no free space.
    transport->routes["GET /System/Configuration/livetv"] = {200, R"({"RecordingPath": "D:\\Recordings"})"};
    CHECK_FALSE(backend.recording_settings().disk);
}

TEST_CASE("a Jellyfin timer with a conflict status has a conflict")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Channels"] = {200, kChannels};
    transport->routes["GET /LiveTv/Timers"] = {200, R"json({"Items": [
      {"Id": "t1", "Name": "A", "ChannelId": "chan-a", "Status": "ConflictedOk",
       "StartDate": "2099-01-01T00:00:00.0000000Z", "EndDate": "2099-01-01T00:30:00.0000000Z"},
      {"Id": "t2", "Name": "B", "ChannelId": "chan-a", "Status": "ConflictedNotOk",
       "StartDate": "2099-01-01T01:00:00.0000000Z", "EndDate": "2099-01-01T01:30:00.0000000Z"}]})json"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    auto jobs = backend.scheduled_recordings();
    REQUIRE(jobs.size() == 2);
    CHECK(jobs[0].conflict);
    CHECK_FALSE(jobs[0].failed);
    CHECK(jobs[1].conflict);
    CHECK(jobs[1].failed);
}

TEST_CASE("with transcode, the Jellyfin backend plays the HLS stream of the server without the token")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["POST /Items/chan-a/PlaybackInfo"] = {200, R"json({"PlaySessionId": "play-1", "MediaSources": [{
      "Id": "source-1", "LiveStreamId": "live-1",
      "TranscodingUrl": "/videos/chan-a/master.m3u8?DeviceId=device-1&MediaSourceId=source-1&api_key=secret-token&VideoCodec=h264",
      "MediaStreams": []}]})json"};
    transport->routes["POST /Items/rec-1/PlaybackInfo"] = {200, R"json({"PlaySessionId": "play-2", "MediaSources": [{
      "Id": "file-1", "TranscodingUrl": "/videos/rec-1/master.m3u8?ApiKey=secret-token&MediaSourceId=file-1",
      "MediaStreams": []}]})json"};
    transport->routes["POST /Sessions/Playing/Stopped"] = {204, ""};
    transport->routes["DELETE /Videos/ActiveEncodings"] = {204, ""};
    transport->routes["POST /LiveStreams/Close"] = {204, ""};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    CHECK(backend.can_transcode());

    GuideChannelInfo channel;
    channel.id = "chan-a";
    auto stream = backend.open_channel(channel, StreamFormat::Transcoded);
    auto open = nlohmann::json::parse(transport->find("POST", "/Items/chan-a/PlaybackInfo")->body);
    CHECK(open["EnableTranscoding"] == true);
    CHECK(open["EnableDirectStream"] == false);
    CHECK(open["DeviceProfile"]["TranscodingProfiles"][0]["VideoCodec"] == "h264");
    CHECK(stream->request().url ==
          "http://192.0.2.10:8096/videos/chan-a/master.m3u8?DeviceId=device-1&MediaSourceId=source-1&VideoCodec=h264");
    stream->stop();
    CHECK(transport->find("DELETE", "/Videos/ActiveEncodings") != nullptr);
    CHECK(transport->find("POST", "/LiveStreams/Close") != nullptr);

    auto recordings = backend.recordings();
    REQUIRE(recordings);
    Episode episode;
    episode.id = "rec-1";
    episode.media_key = "file-1";
    auto recording = recordings->open(episode, StreamFormat::Transcoded);
    auto body = nlohmann::json::parse(transport->find("POST", "/Items/rec-1/PlaybackInfo")->body);
    CHECK(body["AutoOpenLiveStream"] == false);
    CHECK(body["MediaSourceId"] == "file-1");
    CHECK(recording->request().url == "http://192.0.2.10:8096/videos/rec-1/master.m3u8?MediaSourceId=file-1");
    CHECK_FALSE(recording->needs_reports());

    // The original format sends no request and plays the file.
    size_t sent = transport->sent.size();
    auto original = recordings->open(episode, StreamFormat::Original);
    CHECK(transport->sent.size() == sent);
    CHECK(original->request().url.find("master.m3u8") == std::string::npos);
}

TEST_CASE("the Jellyfin backend reads the commercial segments of a recording")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /MediaSegments/rec-1"] = {200, R"json({"Items": [
      {"Id": "s1", "ItemId": "rec-1", "Type": "Commercial", "StartTicks": 6000000000, "EndTicks": 7800000000},
      {"Id": "s2", "ItemId": "rec-1", "Type": "Intro", "StartTicks": 0, "EndTicks": 300000000}]})json"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    auto recordings = backend.recordings();
    REQUIRE(recordings);
    CHECK(recordings->loads_commercials());
    Episode episode;
    episode.id = "rec-1";
    auto breaks = recordings->commercial_breaks(episode);
    CHECK(transport->sent.back().url.find("/MediaSegments/rec-1?includeSegmentTypes=Commercial") != std::string::npos);
    REQUIRE(breaks.size() == 1);
    CHECK(breaks[0] == std::pair<double, double>(600, 780));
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
    auto stream = backend.open_channel(channel, StreamFormat::Original);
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
    auto session = client->open("chan-a", false);
    CHECK(session.video_codec == "mpeg2video");
    CHECK(session.audio_codec == "ac3");
    CHECK_THROWS_AS(client->close(session), ApiError);
    CHECK(transport->sent.back().url.find("/LiveStreams/Close") != std::string::npos);

    transport->routes["POST /Items/chan-a/PlaybackInfo"] = {200, R"({"ErrorCode": "NoCompatibleStream"})"};
    CHECK_THROWS_AS(client->open("chan-a", false), jellyfin::TuneError);

    // Status 500: no free tuner.
    transport->routes["POST /Items/chan-a/PlaybackInfo"] = {500, ""};
    std::string message;
    try {
        client->open("chan-a", false);
    } catch (const jellyfin::TuneError& e) {
        message = e.what();
    }
    CHECK(message.find("tuners may be in use") != std::string::npos);
}

namespace {

// A recording that continues, a completed recording that the server named after its file, a
// second episode of the same series, and a movie.
const char* kRecordings = R"json({"TotalRecordCount": 4, "Items": [
  {"Id": "rec-1", "Type": "Recording", "Name": "Example Show", "SeriesName": "Example Show",
   "SeriesId": "series-1", "SeriesPrimaryImageTag": "tag-s1", "Status": "InProgress",
   "ParentIndexNumber": 2026, "IndexNumber": 101, "DateCreated": "2026-01-02T00:00:00.0000000Z",
   "StartDate": "2026-01-02T00:00:00.0000000Z", "EndDate": "2026-01-02T00:30:00.0000000Z",
   "ChannelName": "WAAA", "ImageTags": {"Primary": "tag-r1"},
   "UserData": {"PlaybackPositionTicks": 0, "Played": false},
   "MediaSources": [{"Id": "source-r1", "Protocol": "File", "Container": "ts"}]},
  {"Id": "rec-2", "Type": "Episode", "Name": "Example Show S2026E100", "SeriesName": "Example Show",
   "SeriesId": "series-1", "ParentIndexNumber": 2026, "IndexNumber": 100, "RunTimeTicks": 18000000000,
   "DateCreated": "2026-01-01T00:00:00.0000000Z", "ImageTags": {},
   "UserData": {"PlaybackPositionTicks": 6000000000, "Played": false},
   "MediaSources": [{"Id": "source-r2"}]},
  {"Id": "rec-3", "Type": "Episode", "Name": "The Pilot", "SeriesName": "Example Show",
   "SeriesId": "series-1", "ParentIndexNumber": 2, "IndexNumber": 5, "RunTimeTicks": 18000000000,
   "Overview": "An example episode.", "OfficialRating": "TV-PG", "Genres": ["Comedy"],
   "DateCreated": "2025-12-31T00:00:00.0000000Z", "UserData": {"Played": true},
   "MediaSources": [{"Id": "source-r3"}]},
  {"Id": "rec-4", "Type": "Movie", "Name": "Example Movie", "IsMovie": true, "RunTimeTicks": 72000000000,
   "DateCreated": "2026-01-03T00:00:00.0000000Z", "MediaSources": [{"Id": "source-r4"}]}]})json";

}  // namespace

TEST_CASE("the Jellyfin backend lists the recordings by series")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Recordings"] = {200, kRecordings};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token",
                                                     "user-1", transport);
    jellyfin::Backend backend(client);
    auto recordings = backend.recordings();
    REQUIRE((recordings != nullptr));
    CHECK_FALSE(recordings->can_delete());

    auto list = recordings->list();
    const auto& sent = transport->sent.at(0);
    CHECK(sent.url.find("/LiveTv/Recordings?userId=user-1&") != std::string::npos);
    CHECK(sent.url.find("secret-token") == std::string::npos);
    CHECK(sent.header("Authorization").find("Token=\"secret-token\"") != std::string::npos);

    REQUIRE(list.shows.size() == 2);
    REQUIRE(list.episodes.size() == 4);
    const auto& show = list.shows[0];
    CHECK(show.id == "series-1");
    CHECK(show.name == "Example Show");
    CHECK(show.episode_count == 3);
    CHECK(show.number_unwatched == 2);
    CHECK(show.image_url == "http://192.0.2.10:8096/Items/series-1/Images/Primary?tag=tag-s1&maxWidth=480");
    CHECK(list.shows[1].id == "item/rec-4");
    CHECK(list.shows[1].name == "Example Movie");

    const auto& recording = list.episodes[0];
    CHECK(recording.show_id == "series-1");
    CHECK(recording.title == "Example Show");
    CHECK(recording.episode_title.empty());
    CHECK_FALSE(recording.season_number);
    CHECK_FALSE(recording.completed);
    CHECK(recording.duration == 1800);
    CHECK(recording.channel == "WAAA");
    CHECK(recording.media_key == "source-r1");
    CHECK(recording.created_at_ms == 1767312000000);

    // The name of the file is not an episode title.
    const auto& renamed = list.episodes[1];
    CHECK(renamed.episode_title.empty());
    CHECK(renamed.completed);
    CHECK(renamed.duration == 1800);
    CHECK(renamed.playback_time == 600);
    CHECK(renamed.image_url.empty());

    const auto& pilot = list.episodes[2];
    CHECK(pilot.episode_title == "The Pilot");
    CHECK(pilot.season_number == 2);
    CHECK(pilot.episode_number == 5);
    CHECK(pilot.watched);
    CHECK(pilot.genres == std::vector<std::string>{"Comedy"});

    auto stream = recordings->stream(recording);
    CHECK(stream.url == "http://192.0.2.10:8096/Videos/rec-1/stream?static=true&mediaSourceId=source-r1");
    REQUIRE(stream.headers.size() == 1);
    CHECK(stream.headers[0].find("Token=\"secret-token\"") != std::string::npos);
}

TEST_CASE("the Jellyfin backend saves the position and the played state of a recording")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["POST /UserItems/rec-1/UserData"] = {200, "{}"};
    transport->routes["POST /UserPlayedItems/rec-1"] = {200, "{}"};
    transport->routes["DELETE /UserPlayedItems/rec-1"] = {200, "{}"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token",
                                                     "user-1", transport);
    jellyfin::Backend backend(client);
    auto recordings = backend.recordings();

    recordings->set_position("rec-1", 95, 1800);
    CHECK(transport->sent.back().url == "http://192.0.2.10:8096/UserItems/rec-1/UserData?userId=user-1");
    CHECK(transport->sent.back().body == R"({"PlaybackPositionTicks":950000000})");

    recordings->set_watched("rec-1", true);
    CHECK(transport->sent.back().method == "POST");
    CHECK(transport->sent.back().url == "http://192.0.2.10:8096/UserPlayedItems/rec-1?userId=user-1");

    recordings->set_watched("rec-1", false);
    REQUIRE(transport->sent.size() == 4);
    CHECK(transport->sent[2].method == "DELETE");
    CHECK(transport->sent[3].body == R"({"PlaybackPositionTicks":0})");
}

// A timer of a series with its program, a timer without a program, a cancelled episode and a
// completed timer.
const char* kTimers = R"json({"TotalRecordCount": 4, "Items": [
  {"Id": "timer-1", "Name": "Example Show", "ChannelId": "chan-a", "ChannelName": "WAAA", "Status": "New",
   "SeriesTimerId": "series-timer-1", "ProgramId": "prog-1",
   "StartDate": "2026-01-01T00:00:00.0000000Z", "EndDate": "2026-01-01T00:30:00.0000000Z",
   "PrePaddingSeconds": 60, "PostPaddingSeconds": 120,
   "ProgramInfo": {"Id": "prog-1", "ChannelId": "chan-a", "Name": "Example Show", "EpisodeTitle": "The Pilot",
     "StartDate": "2026-01-01T00:00:00.0000000Z", "EndDate": "2026-01-01T00:30:00.0000000Z",
     "ParentIndexNumber": 2, "IndexNumber": 5, "IsSeries": true, "ImageTags": {"Primary": "tag-p1"}}},
  {"Id": "timer-2", "Name": "Example Movie", "ChannelId": "chan-b", "ChannelName": "Network B", "Status": "InProgress",
   "ProgramId": "prog-3", "Overview": "A movie.",
   "StartDate": "2026-01-01T00:00:00.0000000Z", "EndDate": "2026-01-01T02:00:00.0000000Z"},
  {"Id": "timer-3", "Name": "Example Show", "ChannelId": "chan-a", "Status": "Cancelled", "SeriesTimerId": "series-timer-1",
   "StartDate": "2026-01-02T00:00:00.0000000Z", "EndDate": "2026-01-02T00:30:00.0000000Z"},
  {"Id": "timer-4", "Name": "Old Show", "ChannelId": "chan-a", "Status": "Completed",
   "StartDate": "2025-12-31T00:00:00.0000000Z", "EndDate": "2025-12-31T00:30:00.0000000Z"}]})json";

TEST_CASE("the Jellyfin backend lists the timers with the channel numbers of the guide")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Channels"] = {200, kChannels};
    transport->routes["GET /LiveTv/Timers"] = {200, kTimers};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);

    auto jobs = backend.scheduled_recordings();
    REQUIRE(jobs.size() == 3);

    const auto& episode = jobs[0];
    CHECK(episode.id == "timer-1");
    CHECK(episode.rule_id == "series-timer-1");
    CHECK(episode.channel_id == "chan-a");
    CHECK(episode.channel_name == "WAAA");
    CHECK(episode.channels == std::vector<std::string>{"4"});
    // The job includes the padding. The airing has the times of the program.
    CHECK(episode.time == 1767225600 - 60);
    CHECK(episode.duration == 1800 + 180);
    REQUIRE(episode.airing);
    CHECK(episode.airing->time == 1767225600);
    CHECK(episode.airing->episode_title == "The Pilot");
    CHECK(episode.airing->season_number == 2);
    CHECK(episode.airing->image == "http://192.0.2.10:8096/Items/prog-1/Images/Primary?tag=tag-p1");
    CHECK_FALSE(episode.skipped);

    Airing guide_airing;
    guide_airing.channel = "4";
    guide_airing.time = 1767225600;
    CHECK(episode.records(guide_airing));

    // Without a program, the timer gives the airing.
    const auto& movie = jobs[1];
    REQUIRE(movie.airing);
    CHECK(movie.airing->title == "Example Movie");
    CHECK(movie.airing->summary == "A movie.");
    CHECK(movie.airing->program_id == "prog-3");
    CHECK(movie.airing->channel == "4.1");
    CHECK(movie.duration == 7200);

    CHECK(jobs[2].skipped);
}

TEST_CASE("the Jellyfin backend records a program with the default timer and cancels the timer")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Channels"] = {200, kChannels};
    transport->routes["GET /LiveTv/Timers/Defaults"] = {200, R"json({"ProgramId": "prog-3", "ChannelId": "chan-b",
        "PrePaddingSeconds": 0, "PostPaddingSeconds": 0, "RecordNewOnly": false})json"};
    transport->routes["POST /LiveTv/Timers"] = {204, ""};
    transport->routes["GET /LiveTv/Timers"] = {200, kTimers};
    transport->routes["DELETE /LiveTv/Timers/timer-2"] = {204, ""};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);
    CHECK(backend.can_record());

    Airing airing;
    airing.program_id = "prog-3";
    auto job = backend.record_airing(airing, GuideChannelInfo());
    CHECK(transport->sent.at(0).url.find("/LiveTv/Timers/Defaults?programId=prog-3") != std::string::npos);
    const auto* create = transport->find("POST", "/LiveTv/Timers");
    REQUIRE(create);
    // The client sends the defaults back as they are.
    CHECK(create->body.find("\"ProgramId\":\"prog-3\"") != std::string::npos);
    CHECK(create->body.find("\"RecordNewOnly\":false") != std::string::npos);
    CHECK(job.id == "timer-2");

    backend.cancel_recording(job);
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(transport->sent.back().url.find("/LiveTv/Timers/timer-2") != std::string::npos);

    // A program that the server does not schedule gives an error.
    airing.program_id = "prog-unknown";
    CHECK_THROWS_AS(backend.record_airing(airing, GuideChannelInfo()), std::runtime_error);
}

TEST_CASE("the Jellyfin backend records a series, skips one airing of it and cancels the series")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Channels"] = {200, kChannels};
    transport->routes["GET /LiveTv/Timers/Defaults"] = {200, R"json({"ProgramId": "prog-1", "ChannelId": "chan-a",
        "RecordAnyChannel": false, "RecordNewOnly": true})json"};
    transport->routes["POST /LiveTv/SeriesTimers"] = {204, ""};
    transport->routes["GET /LiveTv/Programs/prog-1"] = {200, R"json({"Id": "prog-1", "Name": "Example Show",
        "IsSeries": true, "SeriesTimerId": "series-timer-1"})json"};
    transport->routes["GET /LiveTv/SeriesTimers/series-timer-1"] = {200, R"json({"Id": "series-timer-1",
        "Name": "Example Show", "RecordNewOnly": false})json"};
    transport->routes["DELETE /LiveTv/SeriesTimers/series-timer-1"] = {204, ""};
    transport->routes["GET /LiveTv/Timers"] = {200, kTimers};
    transport->routes["DELETE /LiveTv/Timers/timer-1"] = {204, ""};
    transport->routes["POST /LiveTv/Timers"] = {204, ""};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);

    Airing airing;
    airing.program_id = "prog-1";
    airing.categories = {"Series"};
    CHECK(backend.can_record_series(airing));
    CHECK(backend.can_skip());

    auto rule = backend.record_series(airing, GuideChannelInfo(), false);
    const auto* create = transport->find("POST", "/LiveTv/SeriesTimers");
    REQUIRE(create);
    // The defaults of the program, with the choice of the user.
    CHECK(create->body.find("\"ProgramId\":\"prog-1\"") != std::string::npos);
    CHECK(create->body.find("\"RecordNewOnly\":false") != std::string::npos);
    CHECK(rule.id == "series-timer-1");
    CHECK(rule.name == "Example Show");
    CHECK_FALSE(rule.new_only);

    // Skip cancels the timer of the airing. Record sends the timer of the program again.
    auto jobs = backend.scheduled_recordings();
    REQUIRE(!jobs.empty());
    backend.set_skipped(jobs[0], true);
    CHECK(transport->find("DELETE", "/LiveTv/Timers/timer-1"));
    auto again = backend.set_skipped(jobs[0], false);
    CHECK(transport->find("POST", "/LiveTv/Timers"));
    CHECK(again.id == "timer-1");

    backend.cancel_series(rule);
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(transport->sent.back().url.find("/LiveTv/SeriesTimers/series-timer-1") != std::string::npos);

    // A program that is not part of a series has no series recording.
    Airing movie;
    movie.program_id = "prog-3";
    CHECK_FALSE(backend.can_record_series(movie));
}

TEST_CASE("the Jellyfin backend deletes a recording when the user can delete it")
{
    auto transport = std::make_shared<JellyfinTransport>();
    transport->routes["GET /LiveTv/Recordings"] = {200, kRecordings};
    transport->routes["DELETE /Items/rec-1"] = {204, ""};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token",
                                                     "user-1", transport);
    jellyfin::Backend backend(client);
    auto recordings = backend.recordings();

    // The list has no CanDelete. The recording itself has it. rec-1 continues, and a recording
    // that continues always has CanDelete false, so the client asks for rec-2.
    transport->routes["GET /LiveTv/Recordings/rec-2"] = {200, R"json({"Id": "rec-2", "CanDelete": false})json"};
    recordings->list();
    CHECK(transport->sent.back().url.find("/LiveTv/Recordings/rec-2?userId=user-1") != std::string::npos);
    CHECK_FALSE(recordings->can_delete());

    transport->routes["GET /LiveTv/Recordings/rec-2"] = {200, R"json({"Id": "rec-2", "CanDelete": true})json"};
    recordings->list();
    CHECK(recordings->can_delete());
    recordings->delete_recording("rec-1");
    CHECK(transport->sent.back().method == "DELETE");
    CHECK(transport->sent.back().url.find("/Items/rec-1") != std::string::npos);
}

TEST_CASE("the Jellyfin backend searches the programs on the channels of the guide")
{
    auto transport = guide_transport();
    // 2100-01-01: the first two programs have not ended. The last one ended.
    transport->routes["GET /Items"] = {200, R"json({"Items": [
      {"Id": "p1", "ChannelId": "chan-a", "Name": "World News Today", "StartDate": "2100-01-01T00:00:00.0000000Z",
       "EndDate": "2100-01-01T00:30:00.0000000Z"},
      {"Id": "p2", "ChannelId": "chan-b", "Name": "World News Today", "StartDate": "2100-01-01T00:00:00.0000000Z",
       "EndDate": "2100-01-01T00:30:00.0000000Z"},
      {"Id": "p3", "ChannelId": "chan-x", "Name": "World News Today", "StartDate": "2100-01-02T00:00:00.0000000Z",
       "EndDate": "2100-01-02T00:30:00.0000000Z"},
      {"Id": "p4", "ChannelId": "chan-a", "Name": "World News Today", "StartDate": "2001-01-01T00:00:00.0000000Z",
       "EndDate": "2001-01-01T00:30:00.0000000Z"}]})json"};
    auto client = std::make_shared<jellyfin::Client>("http://192.0.2.10:8096", client_info(), "secret-token", "user-1",
                                                     transport);
    jellyfin::Backend backend(client);

    auto results = backend.search_guide("news");
    auto request = transport->find("GET", "/Items?");
    REQUIRE(request);
    CHECK(request->url.find("searchTerm=news&includeItemTypes=LiveTvProgram&recursive=true&limit=100") !=
          std::string::npos);
    // p2 is the same airing on another channel, chan-x is not in the guide, and p4 ended.
    REQUIRE(results.size() == 1);
    CHECK(results[0].channel.id == "chan-a");
    CHECK(results[0].airing.program_id == "p1");
    CHECK_FALSE(results[0].airing.channel.empty());
}
