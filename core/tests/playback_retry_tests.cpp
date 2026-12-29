#include <doctest/doctest.h>

#include "twinlead/playback_retry.hpp"

TEST_CASE("Playback gets one retry until it plays continuously for 30 seconds")
{
    twinlead::PlaybackRetry retry;
    CHECK_FALSE(retry.interrupt(false));
    CHECK(retry.interrupt(true));
    CHECK_FALSE(retry.interrupt(true));
    CHECK_FALSE(retry.update(0, true));
    CHECK_FALSE(retry.update(29'999'999, true));
    CHECK_FALSE(retry.update(30'000'000, false));
    CHECK_FALSE(retry.update(50'000'000, true));
    CHECK_FALSE(retry.update(79'999'999, true));
    CHECK(retry.update(80'000'000, true));
    CHECK(retry.interrupt(true));
}

TEST_CASE("A manual retry cannot start an immediate automatic retry")
{
    twinlead::PlaybackRetry retry;
    retry.manual_retry();
    CHECK_FALSE(retry.interrupt(true));
    retry = {};
    CHECK(retry.interrupt(true));
}
