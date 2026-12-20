#include "worker/job_system.h"

#include "common/log.h"

#include <algorithm>

namespace dvexo::worker {

JobSystem::JobSystem(int threads) {
    for (int i = 0; i < std::max(threads, 1); ++i)
        threads_.emplace_back([this] { run(); });
}

JobSystem::~JobSystem() {
    {
        std::lock_guard lock(mu_);
        stop_ = true;
        for (auto& [_, c] : live_)
            c->cancel();
    }
    cv_.notify_all();
    for (auto& t : threads_)
        t.join();
}

void JobSystem::submit(const std::string& key, std::function<void(dupes::ScanControl&)> fn) {
    auto control = std::make_shared<dupes::ScanControl>();
    {
        std::lock_guard lock(mu_);
        live_[key] = control;
        queue_.push_back(Job{key, control, std::move(fn)});
    }
    cv_.notify_one();
}

void JobSystem::run() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mu_);
            cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
            if (stop_ && queue_.empty()) return;
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        try {
            job.fn(*job.control);
        } catch (const std::exception& e) {
            log::error("worker job {} threw: {}", job.key, e.what());
        } catch (...) {
            log::error("worker job {} threw", job.key);
        }
        std::lock_guard lock(mu_);
        if (auto it = live_.find(job.key); it != live_.end() && it->second == job.control) live_.erase(it);
    }
}

bool JobSystem::cancel(const std::string& key) {
    std::lock_guard lock(mu_);
    auto it = live_.find(key);
    if (it == live_.end()) return false;
    it->second->cancel();
    return true;
}

bool JobSystem::pause(const std::string& key) {
    std::lock_guard lock(mu_);
    auto it = live_.find(key);
    if (it == live_.end()) return false;
    it->second->pause();
    return true;
}

bool JobSystem::resume(const std::string& key) {
    std::lock_guard lock(mu_);
    auto it = live_.find(key);
    if (it == live_.end()) return false;
    it->second->resume();
    return true;
}

void JobSystem::cancel_prefix(const std::string& prefix) {
    std::lock_guard lock(mu_);
    for (auto& [k, c] : live_)
        if (k.starts_with(prefix)) c->cancel();
}

void JobSystem::cancel_all() {
    std::lock_guard lock(mu_);
    for (auto& [_, c] : live_)
        c->cancel();
}

size_t JobSystem::active() const {
    std::lock_guard lock(mu_);
    return live_.size();
}

} // namespace dvexo::worker
