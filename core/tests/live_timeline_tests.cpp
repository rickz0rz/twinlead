#include <doctest/doctest.h>

#include <algorithm>

#include "twinlead/live_timeline.hpp"

using twinlead::LiveTimeline;

namespace {

// A player with a live stream. The stream is 4 seconds ahead of the position at live.
struct Player {
    LiveTimeline timeline;
    double now = 1000;
    double position = 0;
    double start = 0;
    double end = 4;
    bool paused = false;
    bool full = false;

    void run(double seconds)
    {
        for (int i = 0; i < (int)(seconds * 10 + 0.5); i++) {
            now += 0.1;
            if (!paused) {
                position += 0.1;
            }
            if (!full) {
                end += 0.1;
            }
            timeline.update(now, {position, start, end, paused, full});
        }
    }
    bool go(std::optional<double> target)
    {
        if (target) {
            position = *target;
        }
        return target.has_value();
    }
};

}  // namespace

TEST_CASE("LiveTimeline is at live during playback")
{
    Player player;
    player.run(60);
    CHECK(player.timeline.behind() == doctest::Approx(0));
    CHECK(player.timeline.at_live());
    // Forward at live does nothing.
    CHECK_FALSE(player.timeline.seek_by(30));
}

TEST_CASE("LiveTimeline ignores the wait at the start")
{
    Player player;
    player.run(1);
    for (int i = 0; i < 50; i++) {
        player.now += 0.1;
        player.timeline.update(player.now, {player.position, 0, player.end, false, false});
    }
    player.run(10);
    CHECK(player.timeline.behind() < 0.5);
}

TEST_CASE("LiveTimeline is behind after a pause and returns to live")
{
    Player player;
    player.run(60);
    player.paused = true;
    player.run(90);
    CHECK(player.timeline.behind() == doctest::Approx(90).epsilon(0.01));
    player.paused = false;
    player.run(10);
    CHECK(player.timeline.behind() == doctest::Approx(90).epsilon(0.01));
    CHECK(player.timeline.live_in_buffer());
    CHECK(player.go(player.timeline.seek_to_behind(0)));
    player.run(1);
    CHECK(player.timeline.at_live());
    // The player keeps the same distance to the end of the buffer as before.
    CHECK(player.end - player.position == doctest::Approx(4).epsilon(0.05));
}

TEST_CASE("LiveTimeline goes back and forward in the buffer")
{
    Player player;
    player.run(60);
    CHECK(player.go(player.timeline.seek_by(-10)));
    CHECK(player.timeline.behind() == doctest::Approx(10));
    player.run(5);
    CHECK(player.timeline.behind() == doctest::Approx(10).epsilon(0.05));
    // Forward 30 seconds stops at live.
    CHECK(player.go(player.timeline.seek_by(30)));
    CHECK(player.timeline.behind() == doctest::Approx(0));

    // Fast presses add up before the player shows the new position.
    player.run(5);
    CHECK(player.timeline.seek_by(-10));
    CHECK(player.timeline.seek_by(-10));
    CHECK(player.timeline.behind() == doctest::Approx(20));

    // Back stops at the start of the buffer, and then does nothing.
    player.start = 30;
    player.run(0.1);
    auto target = player.timeline.seek_by(-500);
    REQUIRE(target);
    CHECK(*target == doctest::Approx(31));
    CHECK_FALSE(player.timeline.seek_by(-10));
}

TEST_CASE("LiveTimeline knows when the buffer ends before live")
{
    Player player;
    player.run(60);
    player.paused = true;
    player.run(60);
    player.full = true;
    player.run(120);
    CHECK(player.timeline.behind() == doctest::Approx(180).epsilon(0.01));
    CHECK_FALSE(player.timeline.live_in_buffer());
    // The server kept the stream, and the buffer gets it after the pause.
    player.full = false;
    player.paused = false;
    player.end = player.now - 1000 + 4;
    player.run(1);
    CHECK(player.timeline.live_in_buffer());
}

TEST_CASE("LiveTimeline does not count a stop of the stream as behind live")
{
    Player player;
    player.run(60);
    // The server sends nothing for 20 seconds. The player plays 4 seconds and waits.
    double end = player.end;
    for (int i = 0; i < 200; i++) {
        player.now += 0.1;
        player.position = std::min(player.position + 0.1, end);
        player.timeline.update(player.now, {player.position, 0, end, false, false});
    }
    CHECK(player.timeline.at_live());
}

TEST_CASE("LiveTimeline keeps the distance after a jump of the time stamps")
{
    Player player;
    player.run(60);
    player.go(player.timeline.seek_by(-20));
    player.run(5);
    player.position += 5000;
    player.start += 5000;
    player.end += 5000;
    player.run(1);
    CHECK(player.timeline.behind() == doctest::Approx(20).epsilon(0.02));
}

TEST_CASE("LiveTimeline counts a pause before the first frame")
{
    Player player;
    player.paused = true;
    player.run(60);
    CHECK(player.position == 0);
    CHECK(player.timeline.behind() == doctest::Approx(60).epsilon(0.01));
    CHECK(player.go(player.timeline.seek_to_behind(0)));
    player.paused = false;
    player.run(5);
    CHECK(player.timeline.at_live());
}

TEST_CASE("LiveTimeline counts a pause in the first seconds")
{
    Player player;
    player.run(1);
    player.paused = true;
    player.run(30);
    CHECK(player.timeline.behind() == doctest::Approx(30).epsilon(0.02));
}
