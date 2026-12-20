#pragma once
// Multi-index hashing (Norouzi et al., "Fast search in Hamming space with
// multi-index hashing", CVPR 2012) for 64-bit hashes: 4 tables keyed by 16-bit
// substrings. If hamming(a, b) <= r, at least one 16-bit block differs by at
// most r / 4 bits (pigeonhole), so probing every table with all keys within that
// block radius finds every match; candidates are then verified exactly.
//
// Measured on 50k uniform random hashes, r = 10 (bench_dupes): ~35x faster per query than
// a BK-tree, which degrades towards a full scan at large radii.
#include <cstdint>
#include <utility>
#include <vector>

namespace dvexo::dupes {

class MultiIndexHash {
public:
    MultiIndexHash();
    void insert(uint64_t hash, uint32_t id);
    // All (id, distance) with hamming <= radius (0..64). Exact, order unspecified.
    std::vector<std::pair<uint32_t, int>> query(uint64_t hash, int radius) const;
    [[nodiscard]] size_t size() const { return entries_.size(); }

private:
    struct Entry {
        uint64_t hash;
        uint32_t id;
    };
    std::vector<Entry> entries_;
    std::vector<std::vector<uint32_t>> tables_[4]; // [block][16-bit key] -> entry indices
    mutable std::vector<uint32_t> seen_;           // per-entry query stamp (dedup)
    mutable uint32_t stamp_ = 0;
};

} // namespace dvexo::dupes
