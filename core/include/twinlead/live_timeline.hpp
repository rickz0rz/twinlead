// The position of live TV that the user paused or moved back: how far playback is behind live, and
// where a seek can go. The player keeps the last minutes of the stream in its buffer. A seek stays
// in this buffer, because the servers cannot send an earlier part of a live stream.
//
// All values are in seconds. The caller gives the clock, so the tests do not wait.

#pragma once

#include <optional>

namespace twinlead {

class LiveTimeline {
public:
    // Playback counts as live when it is less than this time behind. A short pause or a slow
    // network does not show as "behind live".
    static constexpr double kLiveSeconds = 5;

    struct State {
        double position = 0;      // The player position. 0 when it is not known.
        double buffer_start = 0;  // The part of the stream that the buffer has.
        double buffer_end = 0;
        bool paused = false;       // The user paused it. False when the player waits for data.
        bool buffer_full = false;  // The player stopped reading: the buffer is full, or the stream ended.
    };

    // Call it when a new stream starts.
    void reset() { *this = LiveTimeline(); }
    // Call it on each frame.
    void update(double now, const State& state);

    // The time from the position to live. After a seek, it uses the target at once.
    double behind() const;
    bool at_live() const { return behind() < kLiveSeconds; }
    // False when the buffer ends before live, for example after a pause that was longer than the
    // buffer. Only a new start of the stream then goes to live.
    bool live_in_buffer() const;

    // These give the position for the player, or no value when there is nothing to do. The target
    // stays in the buffer.
    std::optional<double> seek_by(double seconds);
    std::optional<double> seek_to_behind(double behind);

private:
    double current() const { return pending ? *pending : state.position; }

    bool started = false;
    bool settled = false;  // The start of playback is complete, so the live position is known.
    bool gap = false;      // The buffer was full, so it can end before live.
    double played = 0;
    double time = 0;
    double live = 0;  // The player position that is live now.
    State state;
    std::optional<double> pending;  // The target of a seek that the player does not show yet.
    double pending_time = 0;
};

}  // namespace twinlead
