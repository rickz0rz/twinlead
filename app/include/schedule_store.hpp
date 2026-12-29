// The schedule of the current server, for the guide, On Now and the player.
//
// Only the main thread uses the schedule. A request gets the guide on the worker thread, then
// adds it on the main thread.

#pragma once

#include <borealis.hpp>
#include <functional>

#include "twinlead/schedule.hpp"

namespace twinlead {

Schedule& schedule();

// Sent after the schedule changes: new airings, or removed old airings. A view that keeps an
// index into a list of airings finds its airing again by time.
brls::VoidEvent* schedule_updated();

// Gets the guide for from..from+seconds and adds it to the schedule. Only one request is open at
// a time. Returns false, and does not call done, when a request is open. done gets true when the
// request worked. It does not come for a request to a previous server.
bool request_schedule(int64_t from, int seconds, std::function<void(bool ok)> done = nullptr);
bool schedule_request_open();

// The latest guide destination takes priority over earlier jumps. Wait for an active request.
void request_guide_range(int64_t from, int seconds, int64_t needed);
void cancel_pending_guide_range();

// Removes the airings that ended more than one hour ago, at most once each minute. The main loop
// calls it.
void update_schedule();

}  // namespace twinlead
