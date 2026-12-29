#include "schedule_store.hpp"

#include <ctime>
#include <optional>

#include "app_config.hpp"

namespace twinlead {

namespace {

Schedule g_schedule;
brls::VoidEvent g_updated;
// The server generation of the open request, or -1. A request to a previous server does not
// block a request to the new one.
int g_openGeneration = -1;
int64_t g_lastCheck = 0;

struct GuideRequest {
    int generation;
    int64_t from;
    int seconds;
    int64_t needed;
};
std::optional<GuideRequest> g_pending;

void start_pending()
{
    if (!g_pending || schedule_request_open()) return;
    auto request = *g_pending;
    g_pending.reset();
    if (request.generation == server_generation() && !g_schedule.is_loaded(request.needed)) {
        request_schedule(request.from, request.seconds);
    }
}

// Airings that ended this long ago stay, for the live buffer of the player and for a guide that
// shows the start of the current program.
constexpr int64_t kKeepSeconds = 60 * 60;

}  // namespace

Schedule& schedule() { return g_schedule; }

brls::VoidEvent* schedule_updated() { return &g_updated; }

bool schedule_request_open() { return g_openGeneration == server_generation(); }

void request_guide_range(int64_t from, int seconds, int64_t needed)
{
    g_pending = GuideRequest{server_generation(), from, seconds, needed};
    start_pending();
}

void cancel_pending_guide_range() { g_pending.reset(); }

bool request_schedule(int64_t from, int seconds, std::function<void(bool ok)> done)
{
    auto backend = twinlead::backend();
    int generation = server_generation();
    if (!backend || g_openGeneration == generation) {
        return false;
    }
    g_openGeneration = generation;
    brls::async([backend, from, seconds, generation, done]() {
        std::vector<GuideChannel> guide;
        std::string error;
        try {
            guide = backend->guide(from, seconds);
        } catch (const std::exception& e) {
            error = e.what();
        }
        brls::sync([guide = std::move(guide), error, from, seconds, generation, done]() {
            if (g_openGeneration == generation) {
                g_openGeneration = -1;
            }
            // The guide of a previous server must not go into the schedule of the new one.
            if (generation != server_generation()) {
                return;
            }
            if (!error.empty()) {
                brls::Logger::warning("Cannot get the guide from {}: {}", from, error);
                if (done) done(false);
                start_pending();
                return;
            }
            size_t added = g_schedule.add(guide, from, from + seconds);
            brls::Logger::info("Schedule: {} new airings for {} min", added, seconds / 60);
            g_updated.fire();
            if (done) done(true);
            start_pending();
        });
    });
    return true;
}

void update_schedule()
{
    int64_t now = (int64_t)std::time(nullptr);
    if (now - g_lastCheck < 60) {
        return;
    }
    g_lastCheck = now;
    // The guide starts at a half hour, so the time line stays on its steps of 30 minutes.
    int64_t keepFrom = now - kKeepSeconds;
    keepFrom -= keepFrom % (30 * 60);
    size_t removed = g_schedule.remove_before(keepFrom);
    if (removed > 0) {
        brls::Logger::info("Schedule: removed {} ended airings", removed);
    }
    // The views also use the event to update the programs on now, for example after a resume.
    g_updated.fire();
}

}  // namespace twinlead
