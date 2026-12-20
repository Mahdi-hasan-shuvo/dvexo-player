#include "dupes/bk_tree.h"

#include "dupes/dhash.h"

namespace dvexo::dupes {

void BkTree::insert(uint64_t hash, uint32_t id) {
    const auto new_index = static_cast<uint32_t>(nodes_.size());
    nodes_.push_back(Node{hash, id, {}});
    if (new_index == 0) return;
    uint32_t cur = 0;
    for (;;) {
        const auto d = static_cast<uint8_t>(hamming(nodes_[cur].hash, hash));
        uint32_t next = UINT32_MAX;
        for (const auto& [cd, ci] : nodes_[cur].children)
            if (cd == d) {
                next = ci;
                break;
            }
        if (next == UINT32_MAX) {
            nodes_[cur].children.emplace_back(d, new_index);
            return;
        }
        cur = next;
    }
}

std::vector<std::pair<uint32_t, int>> BkTree::query(uint64_t hash, int radius) const {
    std::vector<std::pair<uint32_t, int>> out;
    if (nodes_.empty()) return out;
    std::vector<uint32_t> stack{0};
    while (!stack.empty()) {
        const Node& n = nodes_[stack.back()];
        stack.pop_back();
        const int d = hamming(n.hash, hash);
        if (d <= radius) out.emplace_back(n.id, d);
        for (const auto& [cd, ci] : n.children)
            if (cd >= d - radius && cd <= d + radius) stack.push_back(ci);
    }
    return out;
}

} // namespace dvexo::dupes
