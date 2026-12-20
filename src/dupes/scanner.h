#pragma once
// Folder enumeration for the duplicate finder. Unicode and long paths, does not
// follow reparse points (junctions/symlinks, so no loops), skips folders it cannot
// read and reports them instead of failing.
#include "dupes/scan_control.h"
#include "dupes/types.h"

#include <filesystem>
#include <vector>

namespace dvexo::dupes {

struct ScanOptions {
    std::vector<std::filesystem::path> roots;
    std::vector<std::filesystem::path> exclude; // folders (and everything below them)
    bool include_subfolders = true;
    uint64_t min_size = 1; // bytes; zero-byte files are never duplicates worth reporting
    bool videos = true;
    bool images = true;
    bool audio = true;
    bool other = false; // non-media files (exact matching only)
};

struct ScanSkip {
    std::filesystem::path path;
    std::string reason;
};

struct ScanListing {
    std::vector<FileEntry> files;
    std::vector<ScanSkip> skipped; // access denied, vanished, ...
    bool cancelled = false;
};

ScanListing enumerate_files(const ScanOptions& options, ScanControl* control = nullptr,
                            const ProgressFn& progress = {});

} // namespace dvexo::dupes
