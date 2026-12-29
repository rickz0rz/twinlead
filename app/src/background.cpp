#include "background.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <pthread.h>
#include <vector>

#include <borealis.hpp>

#include "twinlead/http.hpp"

namespace twinlead {
namespace {

struct Work {
    std::weak_ptr<void> query;
    std::function<void()> task;
};

class SearchWorkers {
public:
    SearchWorkers()
    {
        // One worker for each source. The Switch applet has fewer sockets.
        int count = brls::Application::getPlatform()->isApplicationMode() ? 3 : 2;
        for (int i = 0; i < count; ++i) {
            pthread_t thread;
            if (pthread_create(&thread, nullptr, run, this) == 0) workers.push_back(thread);
        }
        brls::Application::getExitEvent()->subscribe([this]() {
            {
                std::lock_guard<std::mutex> lock(mutex);
                stopping = true;
                queue.clear();
            }
            wake.notify_all();
            for (auto worker : workers) pthread_join(worker, nullptr);
        });
    }

    void submit(Work work)
    {
        if (workers.empty()) {
            brls::async([work]() {
                if (!work.query.expired()) work.task();
            });
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (stopping) return;
            queue.erase(std::remove_if(queue.begin(), queue.end(), [](const Work& w) {
                return w.query.expired();
            }), queue.end());
            queue.push_back(std::move(work));
        }
        wake.notify_one();
    }

private:
    static void* run(void* data)
    {
        auto& pool = *static_cast<SearchWorkers*>(data);
        // Do not interrupt a Plex request when a new search starts. Cancel only on exit.
        CurlTransport::thread_cancel = &pool.stopping;
        for (;;) {
            Work work;
            {
                std::unique_lock<std::mutex> lock(pool.mutex);
                pool.wake.wait(lock, [&pool]() { return pool.stopping || !pool.queue.empty(); });
                if (pool.stopping) return nullptr;
                work = std::move(pool.queue.front());
                pool.queue.pop_front();
            }
            if (!work.query.expired()) work.task();
        }
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::atomic<bool> stopping{false};
    std::deque<Work> queue;
    std::vector<pthread_t> workers;
};

}  // namespace

bool search_stopping()
{
    return CurlTransport::thread_cancel && *CurlTransport::thread_cancel;
}

void run_search(std::weak_ptr<void> query, std::function<void()> task)
{
    static SearchWorkers pool;
    pool.submit({std::move(query), std::move(task)});
}

}  // namespace twinlead
