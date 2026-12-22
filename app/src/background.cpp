#include "background.hpp"

#include <pthread.h>

#include <borealis.hpp>

namespace twinlead {

namespace {

void* run(void* data)
{
    auto* task = static_cast<std::function<void()>*>(data);
    (*task)();
    delete task;
    return nullptr;
}

}  // namespace

void run_detached(std::function<void()> task)
{
    // pthreads, as in the image cache. The main thread did not come back from std::thread on the
    // Switch.
    auto* data = new std::function<void()>(std::move(task));
    pthread_t thread;
    if (pthread_create(&thread, nullptr, &run, data) == 0) {
        pthread_detach(thread);
        return;
    }
    brls::Logger::warning("Cannot start a thread. The worker runs the task.");
    brls::async([data]() { run(data); });
}

}  // namespace twinlead
