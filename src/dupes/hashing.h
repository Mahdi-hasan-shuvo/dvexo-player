#pragma once
// Exact-content hashing: XXH3-64 over the first and last 64 KB (cheap pre-filter)
// and streaming XXH3-128 over the whole file. Sequential-scan buffered reads.
#include "common/result.h"
#include "dupes/scan_control.h"
#include "dupes/types.h"

#include <atomic>
#include <cstdint>
#include <filesystem>

namespace dvexo::dupes {

inline constexpr size_t kQuickChunk = 64 * 1024;

// Hash of size + first 64 KB + last 64 KB (whole file when <= 128 KB).
Result<uint64_t> quick_hash(const std::filesystem::path& file);

// Full XXH3-128. `bytes_read` (optional) is advanced as data is read, for progress.
// Returns an error "cancelled" when `control` is cancelled mid-file.
Result<Hash128> full_hash(const std::filesystem::path& file, ScanControl* control = nullptr,
                          std::atomic<uint64_t>* bytes_read = nullptr);

} // namespace dvexo::dupes
