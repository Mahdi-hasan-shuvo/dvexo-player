#include "dupes/scan_control.h"

namespace dvexo::dupes {

void ScanControl::cancel() {
    {
        std::lock_guard lock(mu_);
        cancelled_ = true;
    }
    cv_.notify_all();
}

void ScanControl::pause() {
    std::lock_guard lock(mu_);
    paused_ = true;
}

void ScanControl::resume() {
    {
        std::lock_guard lock(mu_);
        paused_ = false;
    }
    cv_.notify_all();
}

bool ScanControl::cancelled() const {
    std::lock_guard lock(mu_);
    return cancelled_;
}

bool ScanControl::paused() const {
    std::lock_guard lock(mu_);
    return paused_;
}

bool ScanControl::checkpoint() {
    std::unique_lock lock(mu_);
    cv_.wait(lock, [&] { return !paused_ || cancelled_; });
    return !cancelled_;
}

const char* to_string(Phase phase) {
    switch (phase) {
    case Phase::Enumerate:
        return "enumerate";
    case Phase::QuickHash:
        return "quick_hash";
    case Phase::FullHash:
        return "full_hash";
    case Phase::Perceptual:
        return "perceptual";
    case Phase::Grouping:
        return "grouping";
    default:
        return "done";
    }
}

} // namespace dvexo::dupes
