#include "twinlead/live_timeline.hpp"

#include <algorithm>
#include <cmath>

namespace twinlead {
namespace {

// The first seconds of playback set the live position. The player can wait for data in this time.
constexpr double kSettleSeconds = 3;
// A seek is complete when the position is this near to its target.
constexpr double kSeekTolerance = 1.5;
constexpr double kSeekTimeout = 10;
// A larger change of the position without a seek is a jump in the time stamps of the stream.
constexpr double kJumpSeconds = 5;
// The distance of a seek from the ends of the buffer.
constexpr double kStartMargin = 1;
constexpr double kEndMargin = 0.5;
// A seek that moves less than this does nothing.
constexpr double kMinMove = 0.5;

}  // namespace

void LiveTimeline::update(double now, const State& next)
{
    // The first frame can have the position 0, for example when the user pauses before it shows.
    if (next.position <= 0 && (state.position > 0 || next.buffer_end <= 0)) {
        return;
    }
    double elapsed = started ? std::max(now - time, 0.0) : 0;
    double moved = started ? next.position - state.position : 0;
    time = now;
    live += elapsed;

    if (pending && (std::fabs(next.position - *pending) <= kSeekTolerance || now - pending_time > kSeekTimeout)) {
        pending.reset();
    } else if (!pending && started && (moved < -kJumpSeconds || moved > elapsed + kJumpSeconds)) {
        live += moved;
    }
    state = next;

    if (!settled) {
        // A pause or a seek in the first seconds ends the start too.
        if (started && !pending) {
            played += std::max(moved, 0.0);
        }
        settled = pending || played >= kSettleSeconds || (started && next.paused);
        if (!settled) {
            live = next.position;
        }
    }
    started = true;

    double reach = state.buffer_end - current();
    if (state.buffer_full) {
        gap = true;
    } else if (gap && behind() <= reach) {
        gap = false;  // The server kept the stream, and the buffer is complete again.
    }
    // The server can stop the stream for some time. There is then nothing after the buffer.
    if (!gap && state.buffer_end > 0 && behind() > std::max(reach, 0.0)) {
        live = current() + std::max(reach, 0.0);
    }
}

double LiveTimeline::behind() const { return started ? std::max(live - current(), 0.0) : 0; }

bool LiveTimeline::live_in_buffer() const { return !gap || live <= state.buffer_end; }

std::optional<double> LiveTimeline::seek_by(double seconds)
{
    return seek_to_behind(behind() - seconds);
}

std::optional<double> LiveTimeline::seek_to_behind(double target_behind)
{
    if (!started || state.buffer_end <= state.buffer_start) {
        return std::nullopt;
    }
    double from = current();
    double wanted = live - std::max(target_behind, 0.0);
    double last = state.buffer_end - kEndMargin;
    double target = std::max(std::min(wanted, last), std::min(state.buffer_start + kStartMargin, last));
    // Do not move, or move in the wrong direction, at an end of the buffer.
    if (std::fabs(target - from) < kMinMove || (wanted > from) != (target > from)) {
        return std::nullopt;
    }
    pending = target;
    pending_time = time;
    settled = true;
    return target;
}

}  // namespace twinlead
