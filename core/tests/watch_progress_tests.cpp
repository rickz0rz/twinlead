#include <doctest/doctest.h>

#include "twinlead/watch_progress.hpp"

using twinlead::WatchProgress;
using Action = WatchProgress::Action;

TEST_CASE("A rewind replaces a pending watched action and the end sends it again")
{
    WatchProgress progress(400);
    CHECK(progress.update(400.5, 600, false) == Action::None);
    CHECK(progress.update(480, 600, false) == Action::Watched);
    CHECK(progress.update(500, 600, false) == Action::None);
    CHECK(progress.update(200, 600, false) == Action::Position);
    CHECK(progress.update(200, 600, false) == Action::None);
    CHECK(progress.update(490, 600, false) == Action::Watched);
    CHECK(progress.update(600, 600, true) == Action::None);
}

TEST_CASE("A recording with no duration becomes watched at the end")
{
    WatchProgress progress;
    CHECK(progress.update(30, 0, false) == Action::Position);
    CHECK(progress.update(30, 0, true) == Action::Watched);
}
