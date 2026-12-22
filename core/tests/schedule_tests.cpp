#include <doctest/doctest.h>

#include <climits>

#include "twinlead/schedule.hpp"

using namespace twinlead;

namespace {

Airing at(int64_t time, int duration, const std::string& title)
{
    Airing a;
    a.time = time;
    a.duration = duration;
    a.title = title;
    return a;
}

GuideChannel channel(const std::string& number, std::vector<Airing> airings)
{
    GuideChannel entry;
    entry.channel.number = number;
    entry.airings = std::move(airings);
    return entry;
}

}  // namespace

TEST_CASE("Schedule shares one list for each channel")
{
    Schedule schedule;
    SharedAirings kept = schedule.airings("2.1");
    CHECK(schedule.add({channel("2.1", {at(0, 1800, "A"), at(1800, 1800, "B")})}, 0, 3600) == 2);
    // The view that kept the list sees the new airings.
    REQUIRE(kept->size() == 2);
    CHECK((schedule.find("2.1") == kept));
    CHECK((schedule.find("4.1") == nullptr));
    CHECK(schedule.start() == 0);
    CHECK(schedule.end() == 3600);
}

TEST_CASE("Schedule keeps loaded ranges with gaps")
{
    Schedule schedule;
    schedule.add({}, 1000, 2000);
    // A range with no airings is loaded too.
    schedule.add({}, 5000, 6000);
    CHECK(schedule.is_loaded(1000));
    CHECK_FALSE(schedule.is_loaded(2000));
    CHECK(schedule.first_unloaded(1000, 6000) == 2000);
    CHECK(schedule.first_unloaded(1000, 2000) == -1);
    CHECK(schedule.last_unloaded(1000, 6000) == 4999);
    CHECK(schedule.last_unloaded(5000, 6000) == -1);
    ScheduleGap gap = schedule.gap_at(3000);
    CHECK(gap.start == 2000);
    CHECK(gap.end == 5000);
    CHECK(schedule.gap_at(7000).end == INT64_MAX);
    // A range that fills the gap joins the ranges.
    schedule.add({}, 2000, 5000);
    REQUIRE(schedule.loaded().size() == 1);
    CHECK(schedule.first_unloaded(1000, 6000) == -1);
}

TEST_CASE("Schedule removes ended airings and the time before them")
{
    Schedule schedule;
    SharedAirings list = schedule.airings("2.1");
    schedule.add({channel("2.1", {at(0, 1800, "A"), at(1800, 1800, "B"), at(3600, 1800, "C")})}, 0, 5400);
    // B ends at 3600. It is still on at 3000.
    CHECK(schedule.remove_before(3000) == 1);
    REQUIRE(list->size() == 2);
    CHECK(list->front().title == "B");
    CHECK(schedule.start() == 3000);
    CHECK(schedule.loaded().front().first == 3000);
    CHECK(schedule.remove_before(100) == 0);
    schedule.clear();
    CHECK((schedule.find("2.1") == nullptr));
    CHECK(schedule.loaded().empty());
}
