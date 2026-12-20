#include "dupes/multi_index.h"

#include "dupes/dhash.h"

#include <algorithm>
#include <array>
#include <bit>

namespace dvexo::dupes {
namespace {

// All 16-bit masks grouped by popcount: masks_by_bits()[k] = every mask with k bits set.
const std::array<std::vector<uint16_t>, 17>& masks_by_bits() {
    static const auto table = [] {
        std::array<std::vector<uint16_t>, 17> t;
        for (uint32_t m = 0; m < 65536; ++m)
            t[static_cast<size_t>(std::popcount(m))].push_back(static_cast<uint16_t>(m));
        return t;
    }();
    return table;
}

uint16_t block(uint64_t h, int b) {
    return static_cast<uint16_t>(h >> (16 * b));
}

} // namespace

MultiIndexHash::MultiIndexHash() {
    for (auto& t : tables_)
        t.resize(65536);
}

void MultiIndexHash::insert(uint64_t hash, uint32_t id) {
    const auto idx = static_cast<uint32_t>(entries_.size());
    entries_.push_back({hash, id});
    seen_.push_back(0);
    for (int b = 0; b < 4; ++b)
        tables_[b][block(hash, b)].push_back(idx);
}

std::vector<std::pair<uint32_t, int>> MultiIndexHash::query(uint64_t hash, int radius) const {
    std::vector<std::pair<uint32_t, int>> out;
    if (entries_.empty() || radius < 0) return out;
    const int sub = std::min(radius / 4, 16);
    // Probing costs ~4 * C(16, <=sub) lookups; past ~n of them a linear scan is cheaper.
    size_t probes = 0;
    for (int k = 0; k <= sub; ++k)
        probes += masks_by_bits()[static_cast<size_t>(k)].size();
    if (probes * 4 >= entries_.size()) {
        for (const auto& e : entries_)
            if (int d = hamming(e.hash, hash); d <= radius) out.emplace_back(e.id, d);
        return out;
    }
    if (++stamp_ == 0) { // wrapped: reset stamps
        std::fill(seen_.begin(), seen_.end(), 0);
        stamp_ = 1;
    }
    for (int b = 0; b < 4; ++b) {
        const uint16_t key = block(hash, b);
        for (int k = 0; k <= sub; ++k)
            for (uint16_t m : masks_by_bits()[static_cast<size_t>(k)])
                for (uint32_t idx : tables_[b][static_cast<uint16_t>(key ^ m)]) {
                    if (seen_[idx] == stamp_) continue;
                    seen_[idx] = stamp_;
                    if (int d = hamming(entries_[idx].hash, hash); d <= radius)
                        out.emplace_back(entries_[idx].id, d);
                }
    }
    return out;
}

} // namespace dvexo::dupes
