#include <doctest/doctest.h>

#include "twinlead/guide_filter.hpp"
#include "twinlead/channelsdvr/parse.hpp"
#include "fixtures.hpp"

using namespace twinlead;
using namespace twinlead::channelsdvr;

namespace {

Airing airing(std::vector<std::string> categories, std::vector<std::string> genres)
{
    Airing a;
    a.categories = std::move(categories);
    a.genres = std::move(genres);
    return a;
}

}  // namespace

TEST_CASE("categories match the airing")
{
    auto movie = airing({"Movie", "Feature Film"}, {"Romantic Comedy"});
    auto game = airing({"Sports", "Sports event"}, {"Football"});
    auto talk = airing({"Sports non-event"}, {"Talk"});
    auto western = airing({"Episode", "Series"}, {"Drama", "Western"});
    auto crime = airing({"Series"}, {"Crime drama"});
    auto news = airing({"Series"}, {"News", "Weather"});
    auto cartoon = airing({"Series"}, {"Children", "Animated"});

    CHECK(airing_in_category(movie, GuideFilter::Movies));
    CHECK_FALSE(airing_in_category(western, GuideFilter::Movies));
    CHECK(airing_in_category(game, GuideFilter::Sports));
    // As in the web UI, each category that starts with "Sports" counts.
    CHECK(airing_in_category(talk, GuideFilter::Sports));
    CHECK_FALSE(airing_in_category(western, GuideFilter::Sports));
    CHECK(airing_in_category(western, GuideFilter::Drama));
    CHECK(airing_in_category(crime, GuideFilter::Drama));
    CHECK_FALSE(airing_in_category(movie, GuideFilter::Drama));
    CHECK(airing_in_category(news, GuideFilter::News));
    CHECK_FALSE(airing_in_category(airing({"Series"}, {"Newsmagazine"}), GuideFilter::News));
    CHECK(airing_in_category(airing({"Drama"}, {}), GuideFilter::Drama));
    CHECK(airing_in_category(cartoon, GuideFilter::Kids));
    CHECK_FALSE(airing_in_category(news, GuideFilter::Kids));
}

TEST_CASE("filters use the channel or the airing on now")
{
    auto guide = parse::guide(read_fixture("guide.json"));
    REQUIRE(guide.size() == 3);
    const auto& west = guide[0].channel;
    const auto& fox = guide[1].channel;

    CHECK(filter_shows(GuideFilter::All, west, nullptr));
    CHECK(filter_shows(GuideFilter::HD, fox, nullptr));
    CHECK_FALSE(filter_shows(GuideFilter::HD, west, nullptr));
    CHECK(filter_shows(GuideFilter::SD, west, nullptr));
    CHECK(filter_shows(GuideFilter::Favorites, fox, nullptr));
    CHECK_FALSE(filter_shows(GuideFilter::Favorites, west, nullptr));

    // A category filter needs an airing on now.
    CHECK_FALSE(filter_shows(GuideFilter::Drama, west, nullptr));
    CHECK(filter_shows(GuideFilter::Drama, west, &guide[0].airings.at(0)));
    CHECK(filter_shows(GuideFilter::Sports, fox, &guide[1].airings.at(0)));
}

TEST_CASE("filter IDs read back")
{
    for (GuideFilter filter : kGuideFilters) {
        CHECK(filter_from_id(filter_id(filter)) == filter);
    }
    CHECK_FALSE(filter_from_id("collection:news").has_value());
    CHECK(is_category(GuideFilter::Kids));
    CHECK_FALSE(is_category(GuideFilter::Favorites));
}

TEST_CASE("merge_airings adds the airings that do not overlap, and airings_end gives the end")
{
    auto at = [](int64_t time, int duration, const std::string& title) {
        Airing a;
        a.time = time;
        a.duration = duration;
        a.title = title;
        return a;
    };
    std::vector<Airing> airings;
    CHECK(airings_end(airings) == 0);
    CHECK(merge_airings(airings, {at(1000, 1800, "A"), at(2800, 1800, "B")}) == 2);
    CHECK(airings_end(airings) == 4600);

    // The next request starts inside B, so it gives B again. Its airings are not in order.
    CHECK(merge_airings(airings, {at(6400, 1800, "D"), at(2800, 1800, "B"), at(4600, 1800, "C")}) == 2);
    REQUIRE(airings.size() == 4);
    CHECK(airings[2].title == "C");
    CHECK(airings[3].title == "D");
    CHECK(airings_end(airings) == 8200);

    // A request with nothing new adds nothing.
    CHECK(merge_airings(airings, {at(6400, 1800, "D")}) == 0);
    CHECK(merge_airings(airings, {}) == 0);
}

TEST_CASE("merge_airings fills a gap and skips overlaps")
{
    auto at = [](int64_t time, int duration, const std::string& title) {
        Airing a;
        a.time = time;
        a.duration = duration;
        a.title = title;
        return a;
    };
    // Today and, after a jump, tomorrow. The gap is from 2000 to 90000.
    std::vector<Airing> airings = {at(0, 1000, "A"), at(1000, 1000, "B"), at(90000, 1000, "Y")};
    CHECK(merge_airings(airings, {at(1000, 1000, "B"), at(2000, 1000, "C"), at(3000, 1000, "D")}) == 2);
    // An airing that overlaps the end of C and the start of Y, with other start times, is not added.
    CHECK(merge_airings(airings, {at(2500, 1000, "X"), at(89500, 1000, "Z")}) == 0);
    REQUIRE(airings.size() == 5);
    CHECK(airings[2].title == "C");
    CHECK(airings[3].title == "D");
    CHECK(airings[4].title == "Y");
    CHECK(airings_end(airings) == 91000);
}
