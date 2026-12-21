#include <doctest/doctest.h>

#include "twinlead/channelsdvr/backend.hpp"
#include "twinlead/channelsdvr/client.hpp"
#include "twinlead/channelsdvr/parse.hpp"
#include "fixtures.hpp"

#include <nlohmann/json.hpp>

using namespace twinlead;
using namespace twinlead::channelsdvr;

namespace {

struct Fixture {
    std::shared_ptr<FixtureTransport> transport = std::make_shared<FixtureTransport>();
    Client client{"http://dvr.test:8089/", transport};
};

}  // namespace

TEST_CASE_FIXTURE(Fixture, "the base URL loses its trailing slash")
{
    CHECK(client.base_url() == "http://dvr.test:8089");
    client.channels();
    CHECK(transport->requests.at(0) == "http://dvr.test:8089/api/v1/channels");
}

TEST_CASE_FIXTURE(Fixture, "guide sends Unix seconds and the duration")
{
    auto guide = client.guide(1796437292, 3 * 3600);
    CHECK(guide.size() == 3);
    CHECK(transport->requests.at(0) == "http://dvr.test:8089/devices/ANY/guide?time=1796437292&duration=10800");
}

TEST_CASE_FIXTURE(Fixture, "guide rejects an empty window")
{
    CHECK_THROWS_AS(client.guide(0, 0), std::invalid_argument);
}

TEST_CASE_FIXTURE(Fixture, "show episodes escape the identifier")
{
    CHECK_THROWS_AS(client.show_episodes("a/b"), ApiError);
    CHECK(transport->requests.at(0) == "http://dvr.test:8089/api/v1/shows/a%2Fb/episodes");
}

TEST_CASE_FIXTURE(Fixture, "a 404 throws ApiError with the status, path and body")
{
    try {
        client.episode("missing");
        FAIL("expected ApiError");
    } catch (const ApiError& error) {
        CHECK(error.status() == 404);
        CHECK(error.path() == "/api/v1/episodes/missing");
        CHECK(error.body() == "404 not found");
    }
}

TEST_CASE_FIXTURE(Fixture, "stream URLs send no request")
{
    CHECK(client.channel_stream_url("4.1") == "http://dvr.test:8089/devices/ANY/channels/4.1/stream.mpg");
    CHECK(client.channel_stream_url("4.1", channelsdvr::StreamFormat::Hls) ==
          "http://dvr.test:8089/devices/ANY/channels/4.1/hls/master.m3u8");
    CHECK(client.recording_stream_url("395") == "http://dvr.test:8089/dvr/files/395/stream.mpg");
    CHECK(client.recording_stream_url("395", channelsdvr::StreamFormat::Hls) ==
          "http://dvr.test:8089/dvr/files/395/hls/master.m3u8");
    CHECK(transport->requests.empty());
}

TEST_CASE_FIXTURE(Fixture, "the Channels DVR backend opens live TV and recordings in the format of the request")
{
    auto shared = std::make_shared<Client>("http://dvr.test:8089/", transport);
    channelsdvr::Backend backend(shared);
    CHECK(backend.can_transcode());

    GuideChannelInfo channel;
    channel.number = "4.1";
    CHECK(backend.open_channel(channel, twinlead::StreamFormat::Original)->request().url ==
          "http://dvr.test:8089/devices/ANY/channels/4.1/stream.mpg");
    CHECK(backend.open_channel(channel, twinlead::StreamFormat::Transcoded)->request().url ==
          "http://dvr.test:8089/devices/ANY/channels/4.1/hls/master.m3u8");

    Episode episode;
    episode.id = "395";
    auto recordings = backend.recordings();
    REQUIRE(recordings);
    CHECK(recordings->open(episode, twinlead::StreamFormat::Original)->request().url ==
          "http://dvr.test:8089/dvr/files/395/stream.mpg");
    CHECK(recordings->open(episode, twinlead::StreamFormat::Transcoded)->request().url ==
          "http://dvr.test:8089/dvr/files/395/hls/master.m3u8");
    CHECK(transport->requests.empty());
}

TEST_CASE("escape keeps unreserved characters and encodes the others")
{
    CHECK(escape_segment("4.1") == "4.1");
    CHECK(escape_segment("a b/c") == "a%20b%2Fc");
    CHECK_THROWS_AS(escape_segment(""), std::invalid_argument);
}

TEST_CASE_FIXTURE(Fixture, "requests that change a recording use the paths of the web UI")
{
    client.set_playback_time("395", 1234);
    client.set_watched("395", true);
    client.set_watched("395", false);
    client.delete_recording("395");
    client.set_playback_time("395", -5);
    REQUIRE(transport->requests.size() == 5);
    CHECK(transport->requests[0] == "PUT http://dvr.test:8089/dvr/files/395/playback_time/1234");
    CHECK(transport->requests[1] == "PUT http://dvr.test:8089/dvr/files/395/watch");
    CHECK(transport->requests[2] == "PUT http://dvr.test:8089/dvr/files/395/unwatch");
    CHECK(transport->requests[3] == "DELETE http://dvr.test:8089/dvr/files/395");
    CHECK(transport->requests[4] == "PUT http://dvr.test:8089/dvr/files/395/playback_time/0");
}

TEST_CASE_FIXTURE(Fixture, "schedule_recording sends the airing from the guide of the server")
{
    auto guide = client.guide(1796436000, 3600);
    twinlead::Airing airing;
    for (const auto& channel : guide) {
        if (channel.channel.number == "2.4") airing = channel.airings.at(0);
    }
    REQUIRE(airing.title == "The Wild, Wild West");
    transport->requests.clear();

    client.schedule_recording(airing);
    REQUIRE(transport->requests.size() == 3);
    CHECK(transport->requests[0] == "http://dvr.test:8089/devices/ANY/guide?time=1796436000&duration=1");
    CHECK(transport->requests[1] == "http://dvr.test:8089/dvr");
    CHECK(transport->requests[2] == "POST http://dvr.test:8089/dvr/jobs/new");
    auto body = nlohmann::json::parse(transport->bodies.at(0));
    CHECK(body["Name"] == "The Wild, Wild West");
    // The airing started in the past, so the job has no start padding. The end padding of the
    // server (60 seconds) is added.
    CHECK(body["Time"] == 1796436000);
    CHECK(body["Duration"] == airing.duration + 60);
    CHECK(body["Channels"] == nlohmann::json::array({"2.4"}));
    CHECK(body["Airing"]["Channel"] == "2.4");
    CHECK(body["Airing"]["Time"] == 1796436000);
    // The airing keeps the fields that the app does not read.
    CHECK(body["Airing"].contains("FullSummary"));
}

TEST_CASE("a job for an airing that has not started gets both paddings")
{
    const char* guide = R"json([{"Channel": {"Number": "2.1"}, "Airings": [
      {"Channel": "2.1", "Time": 2000, "Duration": 1800, "Title": "Example"}]}])json";
    twinlead::Airing airing;
    airing.channel = "2.1";
    airing.time = 2000;
    auto body = nlohmann::json::parse(parse::new_job_request(guide, airing, {120, 300}, 1000));
    CHECK(body["Time"] == 2000 - 120);
    CHECK(body["Duration"] == 1800 + 120 + 300);
    // An airing that is on now gets only the end padding.
    body = nlohmann::json::parse(parse::new_job_request(guide, airing, {120, 300}, 2500));
    CHECK(body["Time"] == 2000);
    CHECK(body["Duration"] == 1800 + 300);
}

TEST_CASE_FIXTURE(Fixture, "recording_settings reads the padding and the disk of /dvr")
{
    auto settings = client.recording_settings();
    REQUIRE(settings.padding);
    CHECK(settings.padding->start_seconds == 60);
    CHECK(settings.padding->end_seconds == 60);
    REQUIRE(settings.disk);
    CHECK(settings.disk->free == 247743504384);
    CHECK(settings.disk->total == 999826612224);
    CHECK_FALSE(parse::dvr_settings("{}").padding);
    CHECK(parse::dvr_settings(R"({"padding": {"start": "", "end": 30}})").padding->end_seconds == 30);
}

TEST_CASE_FIXTURE(Fixture, "schedule_recording fails when the guide does not have the airing")
{
    twinlead::Airing airing;
    airing.channel = "99.9";
    airing.time = 1796436000;
    CHECK_THROWS_AS(client.schedule_recording(airing), std::runtime_error);
    CHECK(transport->bodies.empty());
}

TEST_CASE_FIXTURE(Fixture, "jobs are cancelled with DELETE and skipped with PUT")
{
    client.cancel_recording("1796525940-5");
    client.set_job_skipped("1796525940-5", true);
    client.set_job_skipped("1796525940-5", false);
    CHECK(transport->requests.at(0) == "DELETE http://dvr.test:8089/dvr/jobs/1796525940-5");
    CHECK(transport->requests.at(1) == "PUT http://dvr.test:8089/dvr/jobs/1796525940-5/skip");
    CHECK(transport->requests.at(2) == "PUT http://dvr.test:8089/dvr/jobs/1796525940-5/unskip");
}

TEST_CASE_FIXTURE(Fixture, "a job records the airing at its start time on each of its channels")
{
    auto jobs = client.recording_jobs();
    REQUIRE(jobs.size() == 1);
    twinlead::Airing airing;
    airing.time = 1796526000;
    airing.channel = "16.1";
    CHECK(jobs[0].records(airing));
    airing.channel = "2.4";
    CHECK_FALSE(jobs[0].records(airing));
    airing.channel = "16.1";
    airing.time = 1796525940;  // The job time includes the padding. The airing time does not.
    CHECK_FALSE(jobs[0].records(airing));
}

TEST_CASE_FIXTURE(Fixture, "toggle favorite sends the source and the channel number")
{
    client.toggle_favorite("1234ABCD", "2.4");
    REQUIRE(transport->requests.size() == 1);
    CHECK(transport->requests[0] == "PUT http://dvr.test:8089/devices/1234ABCD/channels/2.4/toggle_favorite");
    CHECK(parse::channel_favorite(R"({"GuideNumber":"2.4","Favorite":true})"));
    CHECK(parse::channel_favorite(R"({"GuideNumber":"2.4","Favorite":1})"));
    CHECK_FALSE(parse::channel_favorite(R"({"GuideNumber":"2.4","Favorite":0})"));
    CHECK_FALSE(parse::channel_favorite(R"({"GuideNumber":"2.4"})"));
}

TEST_CASE_FIXTURE(Fixture, "channel collections read the channel IDs in order")
{
    auto collections = client.channel_collections();
    REQUIRE(collections.size() == 2);
    CHECK(collections[0].slug == "my-favorites");
    CHECK(collections[0].name == "My Favorites");
    CHECK(collections[0].channel_ids == std::vector<std::string>{"2.2", "2", "not-in-guide"});
    CHECK(collections[1].channel_ids.empty());
}

TEST_CASE_FIXTURE(Fixture, "a channel goes into a collection and out of it, and other values stay")
{
    auto added = client.set_collection_channel("my-favorites", "5", true);
    CHECK(added.channel_ids == std::vector<std::string>{"2.2", "2", "not-in-guide", "5"});
    auto removed = client.set_collection_channel("my-favorites", "2", false);
    CHECK(removed.channel_ids == std::vector<std::string>{"2.2", "not-in-guide"});

    REQUIRE(transport->requests.size() == 4);
    CHECK(transport->requests[0] == "http://dvr.test:8089/dvr/collections/channels/my-favorites");
    CHECK(transport->requests[1] == "PUT http://dvr.test:8089/dvr/collections/channels/my-favorites");
    auto body = nlohmann::json::parse(transport->bodies[1]);
    CHECK(body["name"] == "My Favorites");
    CHECK(body["ExtraValue"] == 7);

    // A channel that is in the collection already moves to the end, and is not there twice.
    auto again = nlohmann::json::parse(parse::collection_with_channel(R"({"items":["a","b"]})", "a", true));
    CHECK(again["items"] == nlohmann::json({"b", "a"}));
    auto empty = nlohmann::json::parse(parse::collection_with_channel(R"({"items":null})", "a", true));
    CHECK(empty["items"] == nlohmann::json({"a"}));
}

TEST_CASE_FIXTURE(Fixture, "recording rules read the series and the new-only filter")
{
    auto rules = client.recording_rules();
    REQUIRE(rules.size() == 2);
    CHECK(rules[0].id == "2");
    CHECK(rules[0].series_id == "10002");
    CHECK(rules[0].new_only);
    CHECK_FALSE(rules[0].paused);
    CHECK(rules[0].num_jobs == 1);
    CHECK_FALSE(rules[1].new_only);
    CHECK(rules[1].paused);
}

TEST_CASE_FIXTURE(Fixture, "a series pass sends the body of the web UI")
{
    twinlead::Airing airing;
    airing.title = "Example Show";
    airing.series_id = "10002";
    airing.image = "https://example.com/p.jpg";
    client.create_series_pass(airing, true);
    client.create_series_pass(airing, false);
    client.delete_rule("7");
    REQUIRE(transport->requests.size() == 5);
    CHECK(transport->requests[0] == "http://dvr.test:8089/dvr");
    CHECK(transport->requests[1] == "POST http://dvr.test:8089/dvr/rules/new");
    auto newOnly = nlohmann::json::parse(transport->bodies[0]);
    CHECK(newOnly["Name"] == "Example Show");
    CHECK(newOnly["PaddingStart"] == 60);
    CHECK(newOnly["PaddingEnd"] == 60);
    CHECK(newOnly["Image"] == "https://example.com/p.jpg");
    CHECK(newOnly["EQ"] == nlohmann::json({{"SeriesID", "10002"}, {"Tags", "New"}}));
    auto all = nlohmann::json::parse(transport->bodies[1]);
    CHECK(all["EQ"] == nlohmann::json({{"SeriesID", "10002"}}));
    CHECK(transport->requests[4] == "DELETE http://dvr.test:8089/dvr/rules/7");

    airing.series_id.clear();
    CHECK_THROWS_AS(client.create_series_pass(airing, true), std::invalid_argument);
}

