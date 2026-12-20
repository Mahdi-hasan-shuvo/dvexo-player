#pragma once
// Perceptual similarity: video signatures (N dHashes + duration), duration-window
// candidate pruning, multi-index (MIH) image matching, and union-find grouping.
#include <cstdint>
#include <utility>
#include <vector>

namespace dvexo::dupes {

struct SimilarityOptions {
    int threshold = 10;                     // max mean Hamming distance, 0..64
    double duration_tolerance_ratio = 0.02; // ±2 % of the longer duration ...
    double duration_tolerance_s = 2.0;      // ... or ±2 s, whichever is larger
};

// Fixed relative positions of the frames that make up a video signature.
inline constexpr double kSignatureFractions[] = {0.10, 0.30, 0.50, 0.70, 0.90};
inline constexpr int kSignatureFrames = 5;

struct VideoSignature {
    uint32_t id = 0; // caller's index
    double duration_s = 0.0;
    std::vector<uint64_t> frames; // dHash per frame, same positions for every video
};

bool durations_match(double a, double b, const SimilarityOptions& o);

// Mean Hamming distance over frames. 64 when not comparable (empty or count mismatch).
double video_distance(const VideoSignature& a, const VideoSignature& b);

struct SimilarPair {
    uint32_t a = 0;
    uint32_t b = 0;
    double distance = 0.0;
};

// Sorted by duration, compared only inside the tolerance window: O(n * w) instead of O(n^2).
std::vector<SimilarPair> similar_video_pairs(std::vector<VideoSignature> sigs, const SimilarityOptions& o);

// Same as above without pruning (reference for tests).
std::vector<SimilarPair> similar_video_pairs_brute(const std::vector<VideoSignature>& sigs,
                                                   const SimilarityOptions& o);

// Image hashes (id, dHash); pairs within `threshold` via multi-index hashing (see multi_index.h).
std::vector<SimilarPair> similar_image_pairs(const std::vector<std::pair<uint32_t, uint64_t>>& hashes,
                                             int threshold);

// Connected components over `pairs`; only components with >= 2 members, each sorted by id.
std::vector<std::vector<uint32_t>> group_pairs(const std::vector<SimilarPair>& pairs);

} // namespace dvexo::dupes
