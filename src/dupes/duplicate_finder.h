#pragma once
// End-to-end duplicate scan: enumerate -> exact pipeline (size+family, quick hash,
// full hash) -> perceptual (similar videos/images) -> groups with best-copy
// suggestion. Pure library: no UI, no libmpv; frames come from an IFrameSource.
#include "dupes/frame_source.h"
#include "dupes/media_cache.h"
#include "dupes/scan_control.h"
#include "dupes/scanner.h"
#include "dupes/similarity.h"
#include "dupes/types.h"

#include <vector>

namespace dvexo::dupes {

struct FinderOptions {
    ScanOptions scan;
    bool exact = true;
    bool similar_videos = true;
    bool similar_images = true;
    SimilarityOptions similarity;
    int hash_threads = 2;      // parallel full-hash readers (keep low for spinning disks)
    int decode_threads = 2;    // parallel frame decoders (one IFrameSource each)
    bool retry_failed = false; // re-decode files whose earlier decode failed or crashed
};

struct FinderStats {
    uint64_t files_scanned = 0;
    uint64_t bytes_hashed = 0;
    uint64_t cache_hits = 0;
    uint64_t decoded = 0;
    uint64_t decode_failed = 0;
    int64_t elapsed_ms = 0;
};

struct FinderResult {
    std::vector<DuplicateGroup> groups; // exact groups first, then similar videos, then images
    std::vector<ScanSkip> skipped;      // unreadable folders, locked files, undecodable media
    FinderStats stats;
    bool cancelled = false;
};

// `cache` and `frames` may be null (no persistence / exact matching only).
FinderResult find_duplicates(const FinderOptions& options, MediaCache* cache,
                             const FrameSourceFactory& frames, ScanControl* control = nullptr,
                             const ProgressFn& progress = {});

// Exact stage alone (exposed for tests and benchmarks). Returns groups of indices into `files`.
std::vector<std::vector<size_t>> find_exact_groups(const std::vector<FileEntry>& files, MediaCache* cache,
                                                   int threads, ScanControl* control,
                                                   const ProgressFn& progress,
                                                   std::vector<ScanSkip>* skipped = nullptr,
                                                   FinderStats* stats = nullptr);

} // namespace dvexo::dupes
