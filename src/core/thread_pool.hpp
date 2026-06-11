#pragma once

#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <utility>
#include <vector>

namespace lews {

// ---------------------------------------------------------------------------
// ThreadPool
// ---------------------------------------------------------------------------
// A fixed set of worker threads pulling tasks off a shared queue. enqueue()
// returns a std::future so callers can fan out work and wait on it. The
// destructor drains and joins.
//
// Used to mesh chunks off the main thread (see stream_chunks). Meshing only
// reads the World and writes job-local buffers, so workers run safely in
// parallel as long as the main thread isn't mutating the World — which it
// isn't while it's blocked waiting on the futures.
class ThreadPool {
public:
    explicit ThreadPool(unsigned n = 0) {
        if (n == 0) {
            const unsigned hc = std::thread::hardware_concurrency();
            n = hc > 1 ? hc - 1 : 1;  // leave a core for the main/render thread
        }
        for (unsigned i = 0; i < n; ++i) {
            workers_.emplace_back([this] { worker_loop(); });
        }
    }

    ~ThreadPool() {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            stop_ = true;
        }
        cv_.notify_all();
        for (std::thread& t : workers_) {
            if (t.joinable()) t.join();
        }
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    std::future<void> enqueue(std::function<void()> fn) {
        auto task = std::make_shared<std::packaged_task<void()>>(std::move(fn));
        std::future<void> fut = task->get_future();
        {
            std::unique_lock<std::mutex> lock(mutex_);
            tasks_.emplace([task] { (*task)(); });
        }
        cv_.notify_one();
        return fut;
    }

    unsigned worker_count() const { return static_cast<unsigned>(workers_.size()); }

private:
    void worker_loop() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
                if (stop_ && tasks_.empty()) return;
                job = std::move(tasks_.front());
                tasks_.pop();
            }
            job();
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> tasks_;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_ = false;
};

}  // namespace lews
