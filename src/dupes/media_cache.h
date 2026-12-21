#pragma once
// Persistent hash cache (SQLite, WAL). Rows are keyed by the case-folded full
// path and are only valid while (size, mtime) still match the file on disk, so a
// rescan processes only new or changed files. Thread-safe (internal mutex).
#include "common/result.h"
#include "dupes/types.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

struct sqlite3;

namespace dvexo::dupes {

inline constexpr int kCacheSchemaVersion = 2;

enum class PerceptualState : uint8_t {
    None = 0,       // not computed yet
    Ok = 1,         // dhashes/info valid
    Failed = 2,     // decoder returned an error; do not retry until the file changes
    Attempting = 3, // decode started but never finished: the worker probably crashed on it
};

enum class PerceptualType : uint8_t { None = 0, DHash64 = 1 };

struct CacheRecord {
    uint64_t size = 0;
    int64_t mtime = 0;
    std::optional<uint64_t> quick_hash;
    std::optional<Hash128> full_hash;
    PerceptualState perceptual_state = PerceptualState::None;
    PerceptualType perceptual_type = PerceptualType::None;
    std::vector<uint64_t> dhashes;
    MediaInfo info;
};

class MediaCache {
public:
    // Opens or creates the DB and migrates it to kCacheSchemaVersion.
    static Result<std::unique_ptr<MediaCache>> open(const std::filesystem::path& db_file);
    // Default location: paths::cache_dir() / "media_cache.db".
    static std::filesystem::path default_path();

    ~MediaCache();
    MediaCache(const MediaCache&) = delete;
    MediaCache& operator=(const MediaCache&) = delete;

    // Record for this file if (size, mtime) still match, otherwise nullopt.
    std::optional<CacheRecord> get(const FileEntry& file);

    void put_quick_hash(const FileEntry& file, uint64_t hash);
    void put_full_hash(const FileEntry& file, const Hash128& hash);
    void put_perceptual(const FileEntry& file, const MediaInfo& info, const std::vector<uint64_t>& dhashes);
    void set_perceptual_state(const FileEntry& file, PerceptualState state);

    // Deletes all rows. Returns false on SQL error.
    bool clear();
    int64_t row_count();

private:
    explicit MediaCache(sqlite3* db);
    template <typename Fn> void update(const FileEntry& file, Fn&& fn);
    std::optional<CacheRecord> load_locked(const std::string& key);
    void store_locked(const std::string& key, const CacheRecord& rec);

    std::mutex mu_;
    sqlite3* db_ = nullptr;
};

// Exposed for tests: migrate an open connection from whatever version it has.
Status migrate_cache_schema(sqlite3* db);

} // namespace dvexo::dupes
