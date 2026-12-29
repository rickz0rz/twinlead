#include "catalog_store.hpp"

#include "app_config.hpp"

namespace twinlead {

namespace {

std::shared_ptr<const RecordingList> g_catalog;
int g_generation = -1;
unsigned g_revision = 0;

}  // namespace

unsigned catalog_revision() { return g_revision; }

void invalidate_recording_catalog()
{
    ++g_revision;
    g_catalog.reset();
}

std::shared_ptr<const RecordingList> recording_catalog()
{
    return g_generation == server_generation() ? g_catalog : nullptr;
}

void set_recording_catalog(std::shared_ptr<const RecordingList> list)
{
    ++g_revision;
    g_catalog = std::move(list);
    g_generation = server_generation();
}

}  // namespace twinlead
