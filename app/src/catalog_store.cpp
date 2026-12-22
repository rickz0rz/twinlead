#include "catalog_store.hpp"

#include "app_config.hpp"

namespace twinlead {

namespace {

std::shared_ptr<const RecordingList> g_catalog;
int g_generation = -1;
bool g_subscribed = false;

}  // namespace

std::shared_ptr<const RecordingList> recording_catalog()
{
    return g_generation == server_generation() ? g_catalog : nullptr;
}

void set_recording_catalog(std::shared_ptr<const RecordingList> list)
{
    if (!g_subscribed) {
        g_subscribed = true;
        // A recording that starts, ends or is deleted changes the list. The next user gets it again.
        recordings_changed()->subscribe([]() { g_catalog.reset(); });
    }
    g_catalog = std::move(list);
    g_generation = server_generation();
}

}  // namespace twinlead
