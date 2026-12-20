#pragma once
// BK-tree over 64-bit hashes with Hamming distance. Insert O(log n) typical,
// radius queries visit only branches allowed by the triangle inequality.
#include <cstdint>
#include <utility>
#include <vector>

namespace dvexo::dupes {

class BkTree {
public:
    void insert(uint64_t hash, uint32_t id);

    // All (id, distance) with hamming(hash, stored) <= radius. Order unspecified.
    std::vector<std::pair<uint32_t, int>> query(uint64_t hash, int radius) const;

    [[nodiscard]] size_t size() const { return nodes_.size(); }

private:
    struct Node {
        uint64_t hash;
        uint32_t id;
        std::vector<std::pair<uint8_t, uint32_t>> children; // (distance to this node, node index)
    };
    std::vector<Node> nodes_;
};

} // namespace dvexo::dupes
