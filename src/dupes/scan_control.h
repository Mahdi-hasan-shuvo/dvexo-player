#pragma once
// Cancel / pause flag shared between a running scan and whoever controls it.
// Thread-safe. Long loops call checkpoint(): it blocks while paused and returns
// false once cancelled.
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace dvexo::dupes {

class ScanControl {
public:
    void cancel();
    void pause();
    void resume();
    [[nodiscard]] bool cancelled() const;
    [[nodiscard]] bool paused() const;

    // Blocks while paused. Returns false when cancelled (stop work).
    bool checkpoint();

private:
    mutable std::mutex mu_;
    std::condition_variable cv_;
    bool cancelled_ = false;
    bool paused_ = false;
};

enum class Phase : uint8_t { Enumerate, QuickHash, FullHash, Perceptual, Grouping, Done };

const char* to_string(Phase phase);

struct Progress {
    Phase phase = Phase::Enumerate;
    uint64_t files_done = 0;
    uint64_t files_total = 0; // 0 while unknown (enumeration)
    uint64_t bytes_done = 0;
    uint64_t bytes_total = 0;
    std::wstring current_file;
};

// Called from worker threads; must be cheap and thread-safe. Calls are throttled by the finder.
using ProgressFn = std::function<void(const Progress&)>;

} // namespace dvexo::dupes
