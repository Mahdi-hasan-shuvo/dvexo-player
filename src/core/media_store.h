#pragma once
// MediaStore: per-file state in SQLite (WAL): resume positions, recent files and bookmarks.
// Opened lazily on first use so it costs nothing at startup. UI-thread use only; each
// operation is a single short statement (well under 1 ms on SSD).
#include "common/result.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace dvexo::core {

struct Bookmark {
    int64_t id = 0;
    double time = 0.0;
    std::string note;  // UTF-8
};

struct RecentItem {
    std::filesystem::path path;
    int64_t opened_unix = 0;
};

class MediaStore {
public:
    explicit MediaStore(std::filesystem::path db_file);
    ~MediaStore();
    MediaStore(const MediaStore&) = delete;
    MediaStore& operator=(const MediaStore&) = delete;

    static constexpr int kSchemaVersion = 1;

    // Resume: positions are saved only when meaningful (not in the first 10 s, not in the last 5%).
    static bool worth_resuming(double position, double duration);
    void save_position(const std::filesystem::path& file, double position, double duration);
    std::optional<double> load_position(const std::filesystem::path& file);
    void forget_position(const std::filesystem::path& file);

    void add_recent(const std::filesystem::path& file);
    std::vector<RecentItem> recents(size_t limit = 20);
    void clear_recents();
    bool clear_history();  // recents and resume positions; bookmarks stay. All or nothing.

    int64_t add_bookmark(const std::filesystem::path& file, double time, const std::string& note);
    std::vector<Bookmark> bookmarks(const std::filesystem::path& file);
    void remove_bookmark(int64_t id);

    // Case-insensitive key for a path (NTFS semantics).
    static std::string key_of(const std::filesystem::path& file);

private:
    bool ensure_open();
    Status migrate();
    bool exec(const char* sql);

    std::filesystem::path file_;
    sqlite3* db_ = nullptr;
    bool failed_ = false;
};

} // namespace dvexo::core
