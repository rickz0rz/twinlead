// Work that must not wait in the queue of the Borealis worker.

#pragma once

#include <functional>

namespace twinlead {

// Runs the task on a new thread that nobody waits for. Use it for a request that can take
// seconds, so that it does not hold the worker for other work, for example a tune. When the
// thread does not start, the worker runs the task.
void run_detached(std::function<void()> task);

}  // namespace twinlead
