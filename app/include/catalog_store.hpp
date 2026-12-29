// The recording list of the current server, for the library and the search.
//
// Only the main thread uses it. The library sets it after each load. The search uses it, and
// gets the list only when it is not there.

#pragma once

#include <memory>

#include "twinlead/backend.hpp"

namespace twinlead {

// A load can update the catalog only if no change or newer result has replaced its revision.
unsigned catalog_revision();
void invalidate_recording_catalog();

// The list, or null when the app does not have a current list. A server change or a change of
// the recordings on the server clears it.
std::shared_ptr<const RecordingList> recording_catalog();
void set_recording_catalog(std::shared_ptr<const RecordingList> list);

}  // namespace twinlead
