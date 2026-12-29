#pragma once

#include <functional>
#include <memory>

namespace twinlead {

bool search_stopping();

// Up to three search sources run in parallel. Drop queued work when its query expires.
void run_search(std::weak_ptr<void> query, std::function<void()> task);

}  // namespace twinlead
