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
