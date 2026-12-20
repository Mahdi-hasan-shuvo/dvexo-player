#pragma once
// Small fixed thread pool for worker jobs, with per-job cancel/pause controls.
#include "dupes/scan_control.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dvexo::worker {

class JobSystem {
public:
    explicit JobSystem(int threads);
    ~JobSystem(); // cancels everything and joins

    // Queues `fn`; `key` identifies the job for cancel/pause (connection serial + request id).
    void submit(const std::string& key, std::function<void(dupes::ScanControl&)> fn);
    // Returns false when no running/queued job has this key.
    bool cancel(const std::string& key);
    bool pause(const std::string& key);
    bool resume(const std::string& key);
    void cancel_prefix(const std::string& prefix); // e.g. all jobs of one connection
    void cancel_all();
    [[nodiscard]] size_t active() const; // queued + running

private:
    struct Job {
        std::string key;
        std::shared_ptr<dupes::ScanControl> control;
        std::function<void(dupes::ScanControl&)> fn;
    };
    void run();

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    std::map<std::string, std::shared_ptr<dupes::ScanControl>> live_;
    bool stop_ = false;
    std::vector<std::thread> threads_;
};

} // namespace dvexo::worker
