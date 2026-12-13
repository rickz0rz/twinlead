#include <doctest/doctest.h>

#include "twinlead/channelsdvr/parse.hpp"
#include "fixtures.hpp"

using namespace twinlead;
using namespace twinlead::channelsdvr;

TEST_CASE("server status reads snake_case fields")
{
    auto status = parse::server_status(read_fixture("status.json"));
    CHECK(status.name == "channels-dvr");
    CHECK(status.local_port == 8089);
    CHECK(status.features.at("dvr"));
}

TEST_CASE("dvr status reads stats and activity")
{
    auto dvr = parse::dvr_status(read_fixture("dvr.json"));
    CHECK(dvr.status == "running");
    CHECK(dvr.files == 98);
    REQUIRE(dvr.activity.size() == 1);
    CHECK(dvr.activity.begin()->second.find("Watching") == 0);
}

TEST_CASE("channels read flags")
{
    auto list = parse::channels(read_fixture("channels.json"));
    REQUIRE(list.size() == 3);
    CHECK(list[0].number == "31.3");
    CHECK(list[0].name == "Grit");
    CHECK_FALSE(list[0].logo_url.empty());
    CHECK(list[1].hidden);
    CHECK(list[2].hd);
}

TEST_CASE("episodes read numbers, lists and commercials")
{
    auto list = parse::episodes(read_fixture("episodes.json"));
    const auto& e = list.at(0);
    CHECK(e.id == "395");
    CHECK(e.show_id == "30713987");
    CHECK(e.season_number == 2);
    CHECK(e.episode_number == 9);
    CHECK(e.duration == doctest::Approx(3601.574455));
    CHECK(e.completed);
    CHECK(e.commercials.size() == 12);

    auto breaks = e.commercial_breaks();
    REQUIRE(breaks.size() == 6);
    CHECK(breaks[0].first == doctest::Approx(579.934));
    CHECK(breaks[0].second == doctest::Approx(740.784));
}

TEST_CASE("an odd last commercial value is ignored")
{
    Episode e;
    e.commercials = {1, 2, 3};
    CHECK(e.commercial_breaks().size() == 1);
}

TEST_CASE("show reads by object")
{
    auto s = parse::show(read_fixture("show.json"));
    CHECK(s.name == "99 to Beat");
    CHECK(s.episode_count == 8);
    CHECK(s.release_year == 2025);
}

TEST_CASE("guide reads PascalCase channels and airings")
{
    auto guide = parse::guide(read_fixture("guide.json"));
    REQUIRE(guide.size() == 3);

    const auto& west = guide[0];
    CHECK(west.channel.number == "2.4");
    CHECK(west.channel.name == "WEST");
    CHECK(west.channel.id == "2.4");
    CHECK(west.channel.device_id == "1234ABCD");
    CHECK_FALSE(west.channel.hidden);
    CHECK_FALSE(west.channel.favorite);
    CHECK(guide[1].channel.favorite);
    CHECK(guide[1].channel.hd);

    const auto& a = west.airings.at(0);
    CHECK(a.title == "The Wild, Wild West");
    CHECK(a.series_id == "183910");
    CHECK(a.program_id.rfind("EP", 0) == 0);
    CHECK(a.ends_at() == a.time + a.duration);
    CHECK(a.is_on_at(a.time));
    CHECK_FALSE(a.is_on_at(a.ends_at()));
}

TEST_CASE("guide reads the original date and ignores the Raw object")
{
    auto guide = parse::guide(read_fixture("guide.json"));
    CHECK(guide.at(0).airings.at(0).original_date == "1965-11-12");

    auto withRaw = parse::guide(R"([{"Channel": {"Number": "9"}, "Airings": [
        {"Title": "Real", "Raw": {"Title": "Other", "program": {"tmsId": "x"}}, "Time": 10}]}])");
    REQUIRE(withRaw.at(0).airings.size() == 1);
    CHECK(withRaw[0].airings[0].title == "Real");
    CHECK(withRaw[0].airings[0].time == 10);
}

TEST_CASE("guide reads null lists as empty lists")
{
    // guide-now.json has "Directors": null, "Cast": null and "Tags": null.
    auto guide = parse::guide(read_fixture("guide-now.json"));
    REQUIRE_FALSE(guide.at(0).airings.empty());
    for (const auto& a : guide[0].airings) {
        CHECK(a.cast.empty());
        CHECK(a.tags.empty());
    }
}

TEST_CASE("recording jobs read the uppercase ID and the airing")
{
    auto jobs = parse::recording_jobs(read_fixture("jobs.json"));
    REQUIRE(jobs.size() == 1);
    CHECK(jobs[0].id == "1796525940-5");
    CHECK(jobs[0].rule_id == "5");
    REQUIRE(jobs[0].airing.has_value());
    CHECK(jobs[0].airing->title == "Saturday Night Live");
}

TEST_CASE("a value that is not an array gives an empty list")
{
    CHECK(parse::channels("{}").empty());
}

TEST_CASE("JSON that is not valid throws")
{
    CHECK_THROWS(parse::channels("[{"));
}
