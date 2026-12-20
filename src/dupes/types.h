#pragma once
// Plain data types shared by every stage of the duplicate finder.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dvexo::dupes {

enum class MediaKind : uint8_t { Other = 0, Video = 1, Image = 2, Audio = 3 };

const char* to_string(MediaKind kind);

// One file found by the scanner. `mtime` is the raw FILETIME (100 ns since 1601, UTC).
struct FileEntry {
    std::filesystem::path path;
    uint64_t size = 0;
    int64_t mtime = 0;
    MediaKind kind = MediaKind::Other;
};

// Facts about a media file; zero when unknown.
struct MediaInfo {
    double duration_s = 0.0;
    int width = 0;
    int height = 0;
    int64_t bitrate = 0; // bits/s
};

struct Hash128 {
    uint64_t lo = 0;
    uint64_t hi = 0;
    friend bool operator==(const Hash128&, const Hash128&) = default;
    friend auto operator<=>(const Hash128&, const Hash128&) = default;
};

std::string to_hex(const Hash128& h);

enum class MatchKind : uint8_t { Exact = 0, SimilarVideo = 1, SimilarImage = 2 };

const char* to_string(MatchKind kind);

struct GroupItem {
    FileEntry file;
    MediaInfo info;
};

struct DuplicateGroup {
    MatchKind match = MatchKind::Exact;
    std::vector<GroupItem> items; // >= 2 items
    size_t best_index = 0;        // suggested copy to keep (see best_copy.h)
    double distance = 0.0;        // mean Hamming distance for similar groups, 0 for exact
};

} // namespace dvexo::dupes
