#include "dupes/media_cache.h"

#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"

#include <cstring>
#include <sqlite3.h>

namespace dvexo::dupes {
namespace {

struct Stmt {
    sqlite3_stmt* s = nullptr;
    Stmt(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &s, nullptr) != SQLITE_OK) s = nullptr;
    }
    ~Stmt() { sqlite3_finalize(s); }
    explicit operator bool() const { return s != nullptr; }
};

bool exec(sqlite3* db, const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        log::error("media_cache: {} ({})", err ? err : "?", sql);
        sqlite3_free(err);
        return false;
    }
    return true;
}

std::string path_key(const std::filesystem::path& p) {
    return narrow(fold_case(p.wstring()));
}

int read_version(sqlite3* db) {
    Stmt q(db, "SELECT version FROM schema_version LIMIT 1");
    if (!q) return 0; // table missing: fresh DB
    return sqlite3_step(q.s) == SQLITE_ROW ? sqlite3_column_int(q.s, 0) : 0;
}

} // namespace

Status migrate_cache_schema(sqlite3* db) {
    int v = read_version(db);
    if (v > kCacheSchemaVersion) return Error{"media cache was written by a newer version"};
    if (v == kCacheSchemaVersion) return ok_status();
    if (!exec(db, "BEGIN IMMEDIATE")) return Error{"migration: cannot begin"};
    bool ok = true;
    if (v < 1) {
        ok = exec(db, "CREATE TABLE IF NOT EXISTS schema_version(version INTEGER NOT NULL);"
                      "CREATE TABLE IF NOT EXISTS media("
                      " path_key TEXT PRIMARY KEY NOT NULL,"
                      " size INTEGER NOT NULL,"
                      " mtime INTEGER NOT NULL,"
                      " quick_hash INTEGER,"
                      " full_hash BLOB,"
                      " p_state INTEGER NOT NULL DEFAULT 0,"
                      " p_type INTEGER NOT NULL DEFAULT 0,"
                      " dhashes BLOB,"
                      " duration REAL NOT NULL DEFAULT 0,"
                      " width INTEGER NOT NULL DEFAULT 0,"
                      " height INTEGER NOT NULL DEFAULT 0,"
                      " bitrate INTEGER NOT NULL DEFAULT 0,"
                      " updated INTEGER NOT NULL DEFAULT (strftime('%s','now'))"
                      ") WITHOUT ROWID;");
    }
    // v2: pictures are hashed from Windows' decoder instead of mpv's; the two must not be compared.
    if (ok && v < 2) ok = exec(db, "UPDATE media SET p_state = 0 WHERE duration = 0");
    if (ok) ok = exec(db, "DELETE FROM schema_version");
    if (ok) {
        Stmt s(db, "INSERT INTO schema_version(version) VALUES(?)");
        ok = s && sqlite3_bind_int(s.s, 1, kCacheSchemaVersion) == SQLITE_OK &&
             sqlite3_step(s.s) == SQLITE_DONE;
    }
    if (!ok) {
        exec(db, "ROLLBACK");
        return Error{"media cache migration failed"};
    }
    exec(db, "COMMIT");
    return ok_status();
}

std::filesystem::path MediaCache::default_path() {
    return paths::cache_dir() / L"media_cache.db";
}

Result<std::unique_ptr<MediaCache>> MediaCache::open(const std::filesystem::path& db_file) {
    std::error_code ec;
    std::filesystem::create_directories(db_file.parent_path(), ec);
    sqlite3* db = nullptr;
    const std::string utf8 = narrow(db_file.wstring());
    int rc = sqlite3_open_v2(utf8.c_str(), &db,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
    if (rc != SQLITE_OK) {
        std::string msg = db ? sqlite3_errmsg(db) : "out of memory";
        sqlite3_close(db);
        return Error{"cannot open media cache: " + msg};
    }
    sqlite3_busy_timeout(db, 3000);
    exec(db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY;");
    if (auto m = migrate_cache_schema(db); !m) {
        sqlite3_close(db);
        return Error{m.error()};
    }
    return std::unique_ptr<MediaCache>(new MediaCache(db));
}

MediaCache::MediaCache(sqlite3* db) : db_(db) {}

MediaCache::~MediaCache() {
    sqlite3_close(db_);
}

std::optional<CacheRecord> MediaCache::load_locked(const std::string& key) {
    Stmt q(db_, "SELECT size, mtime, quick_hash, full_hash, p_state, p_type, dhashes, duration, width, "
                "height, bitrate"
                " FROM media WHERE path_key = ?");
    if (!q) return std::nullopt;
    sqlite3_bind_text(q.s, 1, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
    if (sqlite3_step(q.s) != SQLITE_ROW) return std::nullopt;
    CacheRecord r;
    r.size = static_cast<uint64_t>(sqlite3_column_int64(q.s, 0));
    r.mtime = sqlite3_column_int64(q.s, 1);
    if (sqlite3_column_type(q.s, 2) != SQLITE_NULL)
        r.quick_hash = static_cast<uint64_t>(sqlite3_column_int64(q.s, 2));
    if (sqlite3_column_type(q.s, 3) == SQLITE_BLOB && sqlite3_column_bytes(q.s, 3) == 16) {
        Hash128 h;
        const auto* b = static_cast<const uint8_t*>(sqlite3_column_blob(q.s, 3));
        std::memcpy(&h.lo, b, 8);
        std::memcpy(&h.hi, b + 8, 8);
        r.full_hash = h;
    }
    r.perceptual_state = static_cast<PerceptualState>(sqlite3_column_int(q.s, 4));
    r.perceptual_type = static_cast<PerceptualType>(sqlite3_column_int(q.s, 5));
    if (sqlite3_column_type(q.s, 6) == SQLITE_BLOB) {
        const int n = sqlite3_column_bytes(q.s, 6) / 8;
        r.dhashes.resize(static_cast<size_t>(n));
        if (n > 0) std::memcpy(r.dhashes.data(), sqlite3_column_blob(q.s, 6), static_cast<size_t>(n) * 8);
    }
    r.info.duration_s = sqlite3_column_double(q.s, 7);
    r.info.width = sqlite3_column_int(q.s, 8);
    r.info.height = sqlite3_column_int(q.s, 9);
    r.info.bitrate = sqlite3_column_int64(q.s, 10);
    return r;
}

void MediaCache::store_locked(const std::string& key, const CacheRecord& r) {
    Stmt s(
        db_,
        "INSERT OR REPLACE INTO media(path_key, size, mtime, quick_hash, full_hash, p_state, p_type, dhashes,"
        " duration, width, height, bitrate, updated)"
        " VALUES(?,?,?,?,?,?,?,?,?,?,?,?, strftime('%s','now'))");
    if (!s) {
        log::error("media_cache: prepare failed: {}", sqlite3_errmsg(db_));
        return;
    }
    sqlite3_bind_text(s.s, 1, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(s.s, 2, static_cast<sqlite3_int64>(r.size));
    sqlite3_bind_int64(s.s, 3, r.mtime);
    if (r.quick_hash)
        sqlite3_bind_int64(s.s, 4, static_cast<sqlite3_int64>(*r.quick_hash));
    else
        sqlite3_bind_null(s.s, 4);
    uint8_t fh[16];
    if (r.full_hash) {
        std::memcpy(fh, &r.full_hash->lo, 8);
        std::memcpy(fh + 8, &r.full_hash->hi, 8);
        sqlite3_bind_blob(s.s, 5, fh, 16, SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_null(s.s, 5);
    }
    sqlite3_bind_int(s.s, 6, static_cast<int>(r.perceptual_state));
    sqlite3_bind_int(s.s, 7, static_cast<int>(r.perceptual_type));
    if (!r.dhashes.empty())
        sqlite3_bind_blob(s.s, 8, r.dhashes.data(), static_cast<int>(r.dhashes.size() * 8), SQLITE_TRANSIENT);
    else
        sqlite3_bind_null(s.s, 8);
    sqlite3_bind_double(s.s, 9, r.info.duration_s);
    sqlite3_bind_int(s.s, 10, r.info.width);
    sqlite3_bind_int(s.s, 11, r.info.height);
    sqlite3_bind_int64(s.s, 12, r.info.bitrate);
    if (sqlite3_step(s.s) != SQLITE_DONE) log::error("media_cache: write failed: {}", sqlite3_errmsg(db_));
}

template <typename Fn> void MediaCache::update(const FileEntry& file, Fn&& fn) {
    const std::string key = path_key(file.path);
    std::lock_guard lock(mu_);
    auto rec = load_locked(key);
    if (!rec || rec->size != file.size || rec->mtime != file.mtime) {
        rec = CacheRecord{}; // file changed: everything derived from the old bytes is stale
        rec->size = file.size;
        rec->mtime = file.mtime;
    }
    fn(*rec);
    store_locked(key, *rec);
}

std::optional<CacheRecord> MediaCache::get(const FileEntry& file) {
    const std::string key = path_key(file.path);
    std::lock_guard lock(mu_);
    auto rec = load_locked(key);
    if (!rec || rec->size != file.size || rec->mtime != file.mtime) return std::nullopt;
    return rec;
}

void MediaCache::put_quick_hash(const FileEntry& file, uint64_t hash) {
    update(file, [&](CacheRecord& r) { r.quick_hash = hash; });
}

void MediaCache::put_full_hash(const FileEntry& file, const Hash128& hash) {
    update(file, [&](CacheRecord& r) { r.full_hash = hash; });
}

void MediaCache::put_perceptual(const FileEntry& file, const MediaInfo& info,
                                const std::vector<uint64_t>& dh) {
    update(file, [&](CacheRecord& r) {
        r.info = info;
        r.dhashes = dh;
        r.perceptual_state = PerceptualState::Ok;
        r.perceptual_type = PerceptualType::DHash64;
    });
}

void MediaCache::set_perceptual_state(const FileEntry& file, PerceptualState state) {
    update(file, [&](CacheRecord& r) { r.perceptual_state = state; });
}

bool MediaCache::clear() {
    std::lock_guard lock(mu_);
    return exec(db_, "DELETE FROM media");
}

int64_t MediaCache::row_count() {
    std::lock_guard lock(mu_);
    Stmt q(db_, "SELECT COUNT(*) FROM media");
    return q && sqlite3_step(q.s) == SQLITE_ROW ? sqlite3_column_int64(q.s, 0) : -1;
}

} // namespace dvexo::dupes
