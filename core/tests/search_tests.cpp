#include <doctest/doctest.h>

#include <map>
#include <mutex>

#include "twinlead/channelsdvr/backend.hpp"
#include "twinlead/channelsdvr/client.hpp"
#include "twinlead/channelsdvr/parse.hpp"
#include "twinlead/search.hpp"

using namespace twinlead;

namespace {

// 2100-01-01 00:00 UTC: an airing at this time has not ended.
constexpr int64_t kFuture = 4102444800;

// Answers with the body of a known path, and 404 for other paths. A path with status 500 fails.
// Another thread can send requests, because the backend asks for some shows at the same time.
class RouteTransport : public HttpTransport {
public:
    std::map<std::string, HttpResponse> routes;
    std::vector<std::string> requests;

    HttpResponse get(const std::string& url) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        requests.push_back(url);
        auto path = url.substr(url.find('/', url.find("://") + 3));
        path = path.substr(0, path.find('?'));
        auto route = routes.find(path);
        return route == routes.end() ? HttpResponse{404, ""} : route->second;
    }

    HttpResponse send(const std::string& method, const std::string& url, const std::string& body) override
    {
        (void)body;
        return get(method == "GET" ? url : url);
    }

private:
    std::mutex mutex_;
};

Airing airing(const std::string& title, const std::string& episode_title, int64_t time, int duration = 3600)
{
    Airing a;
    a.title = title;
    a.episode_title = episode_title;
    a.time = time;
    a.duration = duration;
    return a;
}

GuideSearchResult result(const std::string& number, Airing a)
{
    GuideSearchResult r;
    r.channel.number = number;
    r.airing = std::move(a);
    r.airing.channel = number;
    return r;
}

}  // namespace

TEST_CASE("contains_text ignores the case and trim_search_text removes the outer spaces")
{
    CHECK(contains_text("World News Today", "news"));
    CHECK(contains_text("World News Today", "WORLD"));
    CHECK_FALSE(contains_text("World News Today", "sports"));
    CHECK(trim_search_text("  news \t") == "news");
}

TEST_CASE("match_recordings gives a whole show by its name, and other episodes by their text")
{
    RecordingList list;
    Show cooking;
    cooking.id = "s1";
    cooking.name = "Example Cooking";
    Show news;
    news.id = "s2";
    news.name = "Evening Report";
    Show other;
    other.id = "s3";
    other.name = "Garden Hour";
    list.shows = {cooking, news, other};
    auto episode = [](const std::string& id, const std::string& show, const std::string& title,
                      const std::string& summary, int64_t created) {
        Episode e;
        e.id = id;
        e.show_id = show;
        e.title = title;
        e.summary = summary;
        e.created_at_ms = created;
        return e;
    };
    list.episodes = {
        episode("e1", "s1", "Example Cooking", "Soup.", 100),
        episode("e2", "s1", "Example Cooking", "Bread.", 300),
        episode("e3", "s2", "Evening Report", "A cooking contest in the city.", 200),
        episode("e4", "s3", "Garden Hour", "Roses.", 400),
    };

    auto found = match_recordings(list, " COOKING ");
    REQUIRE(found.episodes.size() == 3);
    // Newest first.
    CHECK(found.episodes[0].id == "e2");
    CHECK(found.episodes[1].id == "e3");
    CHECK(found.episodes[2].id == "e1");
    REQUIRE(found.shows.size() == 2);
    CHECK(found.shows[0].id == "s1");
    CHECK(found.shows[1].id == "s2");

    CHECK(match_recordings(list, "c").episodes.empty());
    CHECK(match_recordings(list, "nothing like this").shows.empty());
}

TEST_CASE("match_recordings gives 40 episodes at most")
{
    RecordingList list;
    Show show;
    show.id = "s1";
    show.name = "Daily Example";
    list.shows.push_back(show);
    for (int i = 0; i < 50; i++) {
        Episode e;
        e.id = "e" + std::to_string(i);
        e.show_id = "s1";
        e.created_at_ms = i;
        list.episodes.push_back(e);
    }
    auto found = match_recordings(list, "daily");
    REQUIRE(found.episodes.size() == kMaxSearchEpisodes);
    CHECK(found.episodes[0].id == "e49");
    for (auto& episode : list.episodes) episode.created_at_ms = 0;
    auto equal = match_recordings(list, "daily");
    REQUIRE(equal.episodes.size() == kMaxSearchEpisodes);
    CHECK(equal.episodes.front().id == "e0");
    CHECK(equal.episodes.back().id == "e39");
}

TEST_CASE("finish_guide_search drops ended airings and repeats, and sorts by start time")
{
    int64_t now = 10000;
    std::vector<GuideSearchResult> results = {
        result("4", airing("Example News", "", 13600)),
        result("5", airing("Example News", "", 13600)),        // The same airing on another channel.
        result("6", airing("Example News", "Late", 13600)),    // Another episode title.
        result("7", airing("Example News", "", 2000, 3600)),   // Ended before now.
        result("8", airing("Example News", "", 9000, 3600)),   // On now.
    };
    auto finished = finish_guide_search(results, now);
    REQUIRE(finished.size() == 3);
    CHECK(finished[0].channel.number == "8");
    CHECK(finished[1].channel.number == "4");
    CHECK(finished[2].channel.number == "6");
}

TEST_CASE("the Channels DVR parser reads the search groups and the channels of the airings")
{
    auto groups = channelsdvr::parse::guide_search_groups(
        R"([{"ID": "1000001", "Name": "World News Today", "Image": "https://images.example/1.jpg"},
            {"Name": "No identifier"}])");
    REQUIRE(groups.size() == 1);
    CHECK(groups[0].id == "1000001");
    CHECK(groups[0].name == "World News Today");

    auto airings = channelsdvr::parse::group_airings(
        R"({"airings": [{"Channel": "1100", "Channels": ["8.2", "1100", "300"], "Time": 4102444800,
             "Duration": 1800, "Title": "World News Today", "Raw": {"big": "data"}}],
            "group": {}, "rules": [], "series": {}, "team": null})");
    REQUIRE(airings.size() == 1);
    CHECK(airings[0].airing.title == "World News Today");
    CHECK(airings[0].channels == std::vector<std::string>{"1100", "8.2", "300"});
    CHECK(channelsdvr::parse::group_airings("{}").empty());
}

TEST_CASE("the Channels DVR backend searches the shows and uses the first channel of the guide")
{
    auto transport = std::make_shared<RouteTransport>();
    transport->routes["/dvr/guide/search/groups"] = {200, R"([
        {"ID": "1000001", "Name": "World News Today"},
        {"ID": "1000002", "Name": "World News Weekend"},
        {"ID": "1000003", "Name": "News Quiz"}])"};
    auto future = std::to_string(kFuture);
    transport->routes["/dvr/guide/airings/1000001"] = {200, R"({"airings": [
        {"Channel": "1100", "Channels": ["8.2", "1100", "300", "9.4"], "Time": )" + future + R"(,
         "Duration": 1800, "Title": "World News Today", "EpisodeTitle": "Monday"},
        {"Channel": "300", "Time": )" + future + R"(, "Duration": 1800, "Title": "World News Today",
         "EpisodeTitle": "Monday"},
        {"Channel": "9.4", "Time": )" + std::to_string(kFuture + 86400) + R"(, "Duration": 1800,
         "Title": "World News Today", "EpisodeTitle": "Tuesday"},
        {"Channel": "777", "Time": )" + future + R"(, "Duration": 1800, "Title": "World News Today",
         "EpisodeTitle": "Not in the guide"},
        {"Channel": "300", "Time": 1000000000, "Duration": 1800, "Title": "World News Today",
         "EpisodeTitle": "Ended"}]})"};
    transport->routes["/dvr/guide/airings/1000002"] = {500, "error"};
    transport->routes["/dvr/guide/airings/1000003"] = {200, R"({"airings": []})"};
    transport->routes["/devices/ANY/guide/now"] = {200, R"([
        {"Channel": {"Number": "1100", "Name": "EXA", "Hidden": true}, "Airings": []},
        {"Channel": {"Number": "8.2", "Name": "EXB"}, "Airings": []},
        {"Channel": {"Number": "300", "Name": "EXC"}, "Airings": []},
        {"Channel": {"Number": "9.4", "Name": "EXD"}, "Airings": []}])"};
    auto client = std::make_shared<channelsdvr::Client>("http://192.0.2.10:8089", transport);
    channelsdvr::Backend backend(client);

    auto results = backend.search_guide(" world news ");
    CHECK(transport->requests.front() == "http://192.0.2.10:8089/dvr/guide/search/groups?q=world%20news");
    REQUIRE(results.size() == 2);
    // 1100 is hidden, so the first channel of the guide is 8.2. The repeat on 300 is dropped.
    CHECK(results[0].channel.number == "8.2");
    CHECK(results[0].channel.name == "EXB");
    CHECK(results[0].airing.channel == "8.2");
    CHECK(results[0].airing.episode_title == "Monday");
    CHECK(results[1].channel.number == "9.4");
    CHECK(results[1].airing.episode_title == "Tuesday");

    CHECK(backend.search_guide("w").empty());
}
