#include "core/media_store.h"

#include "common/log.h"
#include "common/strings.h"

#include <chrono>

#include <sqlite3.h>

namespace dvexo::core {
namespace {

struct Stmt {
    sqlite3_stmt* s = nullptr;
    Stmt(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &s, nullptr); }
    ~Stmt() { sqlite3_finalize(s); }
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;
    explicit operator bool() const { return s != nullptr; }
    Stmt& text(int i, const std::string& v) {
        sqlite3_bind_text(s, i, v.c_str(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
        return *this;
    }
    Stmt& real(int i, double v) {
        sqlite3_bind_double(s, i, v);
        return *this;
    }
    Stmt& int64(int i, int64_t v) {
        sqlite3_bind_int64(s, i, v);
        return *this;
    }
    bool step_row() { return sqlite3_step(s) == SQLITE_ROW; }
    bool run() { return sqlite3_step(s) == SQLITE_DONE; }
};

int64_t unix_now() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

} // namespace

MediaStore::MediaStore(std::filesystem::path db_file) : file_(std::move(db_file)) {}

MediaStore::~MediaStore() {
    if (db_) sqlite3_close(db_);
}

std::string MediaStore::key_of(const std::filesystem::path& file) {
    return narrow(fold_case(file.lexically_normal().wstring()));
}

bool MediaStore::exec(const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db_, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        log::error("sqlite: {} ({})", err ? err : "?", sql);
        sqlite3_free(err);
        return false;
    }
    return true;
}

bool MediaStore::ensure_open() {
    if (db_) return true;
    if (failed_) return false;
    std::error_code ec;
    std::filesystem::create_directories(file_.parent_path(), ec);
    if (sqlite3_open_v2(narrow(file_.wstring()).c_str(), &db_,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
        log::error("cannot open {}", narrow(file_.wstring()));
        sqlite3_close(db_);
        db_ = nullptr;
        failed_ = true;
        return false;
    }
    sqlite3_busy_timeout(db_, 200);
    exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");
    if (auto st = migrate(); !st) {
        log::error("db migrate: {}", st.error());
        failed_ = true;
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }
    return true;
}

Status MediaStore::migrate() {
    int version = 0;
    {
        Stmt q(db_, "PRAGMA user_version");
        if (q && q.step_row()) version = sqlite3_column_int(q.s, 0);
    }
    if (version > kSchemaVersion) return Error{"database is from a newer version"};
    if (version < 1) {
        if (!exec("BEGIN;"
                  "CREATE TABLE IF NOT EXISTS resume(key TEXT PRIMARY KEY, path TEXT NOT NULL, position REAL NOT NULL,"
                  " duration REAL NOT NULL, updated INTEGER NOT NULL);"
                  "CREATE TABLE IF NOT EXISTS recent(key TEXT PRIMARY KEY, path TEXT NOT NULL, opened INTEGER NOT NULL);"
                  "CREATE INDEX IF NOT EXISTS recent_opened ON recent(opened DESC);"
                  "CREATE TABLE IF NOT EXISTS bookmark(id INTEGER PRIMARY KEY, key TEXT NOT NULL, time REAL NOT NULL,"
                  " note TEXT NOT NULL DEFAULT '');"
                  "CREATE INDEX IF NOT EXISTS bookmark_key ON bookmark(key, time);"
                  "PRAGMA user_version=1;"
                  "COMMIT;"))
            return Error{"schema v1 failed"};
    }
    return ok_status();
}

bool MediaStore::worth_resuming(double position, double duration) {
    if (position < 10.0) return false;
    if (duration > 0.0 && position > duration * 0.95) return false;
    if (duration > 0.0 && duration < 60.0) return false;  // short clips always start from the top
    return true;
}

void MediaStore::save_position(const std::filesystem::path& file, double position, double duration) {
    if (!worth_resuming(position, duration)) {
        forget_position(file);
        return;
    }
    if (!ensure_open()) return;
    Stmt s(db_, "INSERT INTO resume(key,path,position,duration,updated) VALUES(?,?,?,?,?) "
                "ON CONFLICT(key) DO UPDATE SET position=excluded.position, duration=excluded.duration,"
                " updated=excluded.updated");
    if (s) s.text(1, key_of(file)).text(2, narrow(file.wstring())).real(3, position).real(4, duration).int64(5, unix_now()).run();
}

std::optional<double> MediaStore::load_position(const std::filesystem::path& file) {
    if (!ensure_open()) return std::nullopt;
    Stmt s(db_, "SELECT position FROM resume WHERE key=?");
    if (s && s.text(1, key_of(file)).step_row()) return sqlite3_column_double(s.s, 0);
    return std::nullopt;
}

void MediaStore::forget_position(const std::filesystem::path& file) {
    if (!ensure_open()) return;
    Stmt s(db_, "DELETE FROM resume WHERE key=?");
    if (s) s.text(1, key_of(file)).run();
}

void MediaStore::add_recent(const std::filesystem::path& file) {
    if (!ensure_open()) return;
    Stmt s(db_, "INSERT INTO recent(key,path,opened) VALUES(?,?,?) "
                "ON CONFLICT(key) DO UPDATE SET opened=excluded.opened, path=excluded.path");
    if (s) s.text(1, key_of(file)).text(2, narrow(file.wstring())).int64(3, unix_now()).run();
    exec("DELETE FROM recent WHERE key NOT IN (SELECT key FROM recent ORDER BY opened DESC LIMIT 100)");
}

std::vector<RecentItem> MediaStore::recents(size_t limit) {
    std::vector<RecentItem> out;
    if (!ensure_open()) return out;
    Stmt s(db_, "SELECT path, opened FROM recent ORDER BY opened DESC LIMIT ?");
    if (!s) return out;
    s.int64(1, static_cast<int64_t>(limit));
    while (s.step_row())
        out.push_back({widen(reinterpret_cast<const char*>(sqlite3_column_text(s.s, 0))), sqlite3_column_int64(s.s, 1)});
    return out;
}

void MediaStore::clear_recents() {
    if (ensure_open()) exec("DELETE FROM recent");
}

bool MediaStore::clear_history() {
    if (!ensure_open()) return false;
    if (exec("BEGIN IMMEDIATE; DELETE FROM recent; DELETE FROM resume; COMMIT;")) return true;
    if (!sqlite3_get_autocommit(db_)) exec("ROLLBACK");
    return false;
}

int64_t MediaStore::add_bookmark(const std::filesystem::path& file, double time, const std::string& note) {
    if (!ensure_open()) return 0;
    Stmt s(db_, "INSERT INTO bookmark(key,time,note) VALUES(?,?,?)");
    if (s && s.text(1, key_of(file)).real(2, time).text(3, note).run()) return sqlite3_last_insert_rowid(db_);
    return 0;
}

std::vector<Bookmark> MediaStore::bookmarks(const std::filesystem::path& file) {
    std::vector<Bookmark> out;
    if (!ensure_open()) return out;
    Stmt s(db_, "SELECT id,time,note FROM bookmark WHERE key=? ORDER BY time");
    if (!s) return out;
    s.text(1, key_of(file));
    while (s.step_row())
        out.push_back({sqlite3_column_int64(s.s, 0), sqlite3_column_double(s.s, 1),
                       reinterpret_cast<const char*>(sqlite3_column_text(s.s, 2))});
    return out;
}

void MediaStore::remove_bookmark(int64_t id) {
    if (!ensure_open()) return;
    Stmt s(db_, "DELETE FROM bookmark WHERE id=?");
    if (s) s.int64(1, id).run();
}

} // namespace dvexo::core
