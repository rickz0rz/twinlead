#include <doctest/doctest.h>

#include "twinlead/channel_entry.hpp"

using namespace twinlead;

namespace {

// The same lineup as in the tests of the Xbox and Windows app.
const std::vector<std::string> kLineup = {"2.1", "4.1", "4.2", "5.1", "11", "41", "102"};

}  // namespace

TEST_CASE("ChannelEntry::find finds the same number")
{
    CHECK(ChannelEntry::find(kLineup, "4.1") == 1u);
    CHECK(ChannelEntry::find(kLineup, "4.2") == 2u);
    CHECK(ChannelEntry::find(kLineup, "41") == 5u);
    CHECK(ChannelEntry::find(kLineup, "11") == 4u);
    CHECK(ChannelEntry::find(kLineup, "102") == 6u);
    CHECK(ChannelEntry::find(kLineup, "04.1") == 1u);
    CHECK(ChannelEntry::find(kLineup, "4.01") == 1u);
}

TEST_CASE("ChannelEntry::find takes the lowest subchannel for a number without a dot")
{
    CHECK(ChannelEntry::find(kLineup, "4") == 1u);
    CHECK(ChannelEntry::find(kLineup, "2") == 0u);
    CHECK(ChannelEntry::find(kLineup, "5") == 3u);
    // The lowest subchannel is by number, not by the order of the lineup.
    CHECK(ChannelEntry::find({"7.3", "7.10", "7.2"}, "7") == 2u);
}

TEST_CASE("ChannelEntry::find finds nothing for a number that no channel has")
{
    CHECK_FALSE(ChannelEntry::find(kLineup, "4.7"));
    CHECK_FALSE(ChannelEntry::find(kLineup, "3"));
    CHECK_FALSE(ChannelEntry::find(kLineup, "999"));
    CHECK_FALSE(ChannelEntry::find(kLineup, ""));
}

TEST_CASE("ChannelEntry::find reads a dash in a channel number as a dot and skips bad numbers")
{
    std::vector<std::string> dashes = {"9-1", "9-2"};
    CHECK(ChannelEntry::find(dashes, "9.2") == 1u);
    CHECK(ChannelEntry::find(dashes, "9") == 0u);
    CHECK(ChannelEntry::find({"", "CNN", "4.1"}, "4.1") == 2u);
}

TEST_CASE("ChannelEntry types digits and one dot")
{
    ChannelEntry entry;
    CHECK_FALSE(entry.add_dot());  // Not first.
    CHECK(entry.add_digit(4));
    CHECK(entry.add_dot());
    CHECK_FALSE(entry.add_dot());  // Only once.
    CHECK(entry.add_digit(1));
    CHECK(entry.text() == "4.1");
    CHECK(entry.active());
    CHECK(entry.take() == "4.1");
    CHECK_FALSE(entry.active());
}

TEST_CASE("ChannelEntry drops a dot at the end, stops at the maximum length and clears")
{
    ChannelEntry entry;
    entry.add_digit(7);
    entry.add_dot();
    CHECK(entry.take() == "7");

    for (size_t i = 0; i < ChannelEntry::kMaxLength; i++) {
        CHECK(entry.add_digit(1));
    }
    CHECK_FALSE(entry.add_digit(1));
    CHECK_FALSE(entry.add_dot());
    CHECK(entry.text().size() == ChannelEntry::kMaxLength);

    entry.clear();
    CHECK_FALSE(entry.active());
    CHECK(entry.take().empty());
}
