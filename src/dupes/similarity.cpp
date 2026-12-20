#include "dupes/similarity.h"

#include "dupes/dhash.h"
#include "dupes/multi_index.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

namespace dvexo::dupes {

bool durations_match(double a, double b, const SimilarityOptions& o) {
    if (a <= 0.0 || b <= 0.0) return false;
    const double tol = std::max(o.duration_tolerance_s, o.duration_tolerance_ratio * std::max(a, b));
    return std::abs(a - b) <= tol;
}

double video_distance(const VideoSignature& a, const VideoSignature& b) {
    if (a.frames.empty() || a.frames.size() != b.frames.size()) return 64.0;
    int sum = 0;
    for (size_t i = 0; i < a.frames.size(); ++i)
        sum += hamming(a.frames[i], b.frames[i]);
    return static_cast<double>(sum) / static_cast<double>(a.frames.size());
}

std::vector<SimilarPair> similar_video_pairs(std::vector<VideoSignature> sigs, const SimilarityOptions& o) {
    std::vector<SimilarPair> out;
    std::erase_if(sigs, [](const VideoSignature& s) { return s.frames.empty() || s.duration_s <= 0.0; });
    std::sort(sigs.begin(), sigs.end(),
              [](const VideoSignature& x, const VideoSignature& y) { return x.duration_s < y.duration_s; });
    for (size_t i = 0; i < sigs.size(); ++i) {
        for (size_t j = i + 1; j < sigs.size(); ++j) {
            // Sorted ascending: once j is out of the window, every later j is too.
            if (!durations_match(sigs[i].duration_s, sigs[j].duration_s, o)) break;
            const double d = video_distance(sigs[i], sigs[j]);
            if (d <= o.threshold) {
                out.push_back({std::min(sigs[i].id, sigs[j].id), std::max(sigs[i].id, sigs[j].id), d});
            }
        }
    }
    return out;
}

std::vector<SimilarPair> similar_video_pairs_brute(const std::vector<VideoSignature>& sigs,
                                                   const SimilarityOptions& o) {
    std::vector<SimilarPair> out;
    for (size_t i = 0; i < sigs.size(); ++i)
        for (size_t j = i + 1; j < sigs.size(); ++j) {
            if (sigs[i].frames.empty() || !durations_match(sigs[i].duration_s, sigs[j].duration_s, o))
                continue;
            const double d = video_distance(sigs[i], sigs[j]);
            if (d <= o.threshold)
                out.push_back({std::min(sigs[i].id, sigs[j].id), std::max(sigs[i].id, sigs[j].id), d});
        }
    return out;
}

std::vector<SimilarPair> similar_image_pairs(const std::vector<std::pair<uint32_t, uint64_t>>& hashes,
                                             int threshold) {
    std::vector<SimilarPair> out;
    MultiIndexHash tree;
    // Query before insert: each pair is reported exactly once.
    for (const auto& [id, h] : hashes) {
        for (const auto& [other, d] : tree.query(h, threshold))
            out.push_back({std::min(id, other), std::max(id, other), static_cast<double>(d)});
        tree.insert(h, id);
    }
    return out;
}

std::vector<std::vector<uint32_t>> group_pairs(const std::vector<SimilarPair>& pairs) {
    std::unordered_map<uint32_t, uint32_t> parent;
    auto find = [&](uint32_t x) {
        parent.try_emplace(x, x);
        uint32_t root = x;
        while (parent[root] != root) root = parent[root];
        while (parent[x] != root) {  // path compression
            const uint32_t next = parent[x];
            parent[x] = root;
            x = next;
        }
        return root;
    };
    for (const auto& p : pairs) {
        uint32_t ra = find(p.a), rb = find(p.b);
        if (ra != rb) parent[std::max(ra, rb)] = std::min(ra, rb);
    }
    std::map<uint32_t, std::vector<uint32_t>> comps;
    for (const auto& [x, _] : parent)
        comps[find(x)].push_back(x);
    std::vector<std::vector<uint32_t>> out;
    for (auto& [_, members] : comps) {
        if (members.size() < 2) continue;
        std::sort(members.begin(), members.end());
        out.push_back(std::move(members));
    }
    return out;
}

} // namespace dvexo::dupes
