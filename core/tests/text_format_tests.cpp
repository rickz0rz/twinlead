#include <doctest/doctest.h>

#include "twinlead/text_format.hpp"

using namespace twinlead;

TEST_CASE("format_bytes uses units of 1000 and rounds as the Xbox and Windows app does")
{
    CHECK(format_bytes(0) == "0 B");
    CHECK(format_bytes(-5) == "0 B");
    CHECK(format_bytes(999) == "999 B");
    CHECK(format_bytes(1500) == "1.5 KB");
    CHECK(format_bytes(271198953472) == "271 GB");
    CHECK(format_bytes(999826612224) == "1 TB");
    CHECK(format_bytes(1200000000000) == "1.2 TB");
    CHECK(format_bytes(12000000000000) == "12 TB");
    CHECK(format_bytes(9960000000) == "10 GB");
}

TEST_CASE("format_minutes rounds to minutes and uses hours from 60 minutes")
{
    CHECK(format_minutes(0) == "0 min");
    CHECK(format_minutes(60) == "1 min");
    CHECK(format_minutes(89) == "1 min");
    CHECK(format_minutes(90) == "2 min");
    CHECK(format_minutes(3600) == "1 hr");
    CHECK(format_minutes(5400) == "1 hr 30 min");
}
