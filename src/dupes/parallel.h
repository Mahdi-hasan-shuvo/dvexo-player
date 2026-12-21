#pragma once
// Internal: tiny parallel-for for the finder's hashing/decoding stages.
#include "common/log.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <thread>
#include <vector>

namespace dvexo::dupes::detail {

// Calls fn(worker_index, item_index) for every item in [0, n) across `threads` threads. An item that
// throws is logged and skipped: an exception leaving a thread would end the process.
template <typename Fn> void parallel_for(size_t n, int threads, Fn&& fn) {
    const size_t t = std::clamp<size_t>(static_cast<size_t>(std::max(threads, 1)), 1, std::max<size_t>(n, 1));
    std::atomic<size_t> next{0};
    auto body = [&](size_t worker) {
        for (size_t i = next.fetch_add(1); i < n; i = next.fetch_add(1))
            try {
                fn(worker, i);
            } catch (const std::exception& e) {
                log::error("dupes: item skipped: {}", e.what());
            }
    };
    if (t == 1) {
        body(0);
        return;
    }
    std::vector<std::jthread> pool;
    pool.reserve(t - 1);
    for (size_t w = 1; w < t; ++w)
        pool.emplace_back(body, w);
    body(0);
}

} // namespace dvexo::dupes::detail
