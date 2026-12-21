#include "common/strings.h"
#include "dupes/media_cache.h"
#include "test_util.h"

#include <doctest/doctest.h>
#include <sqlite3.h>

using namespace dvexo;
using namespace dvexo::dupes;

TEST_CASE("cache stores hashes and invalidates on size/mtime change") {
    test::TempDir tmp;
    auto opened = MediaCache::open(tmp.path() / L"c" / L"media_cache.db");
    REQUIRE(opened.ok());
    auto& cache = *opened.value();

    FileEntry f;
    f.path = tmp.path() / L"\u09AB\u09BE\u0987\u09B2.mkv";
    f.size = 1000;
    f.mtime = 123456789;
    CHECK_FALSE(cache.get(f).has_value());
    cache.put_quick_hash(f, 42);
    cache.put_full_hash(f, Hash128{1, 2});
    MediaInfo info{12.5, 1920, 1080, 5'000'000};
    cache.put_perceptual(f, info, {1, 2, 3, 4, 5});

    auto r = cache.get(f);
    REQUIRE(r.has_value());
    CHECK(*r->quick_hash == 42);
    CHECK(*r->full_hash == Hash128{1, 2});
    CHECK(r->dhashes == std::vector<uint64_t>{1, 2, 3, 4, 5});
    CHECK(r->info.width == 1920);
    CHECK(r->info.duration_s == doctest::Approx(12.5));
    CHECK(r->perceptual_state == PerceptualState::Ok);

    // Path lookup is case-insensitive like NTFS.
    FileEntry upper = f;
    upper.path = tmp.path() / L"\u09AB\u09BE\u0987\u09B2.MKV";
    CHECK(cache.get(upper).has_value());

    FileEntry touched = f;
    touched.mtime += 1;
    CHECK_FALSE(cache.get(touched).has_value());
    // Writing for the changed file resets stale fields.
    cache.put_quick_hash(touched, 7);
    auto r2 = cache.get(touched);
    REQUIRE(r2.has_value());
    CHECK(*r2->quick_hash == 7);
    CHECK_FALSE(r2->full_hash.has_value());
    CHECK(r2->dhashes.empty());
    CHECK_FALSE(cache.get(f).has_value());

    FileEntry resized = touched;
    resized.size = 999;
    CHECK_FALSE(cache.get(resized).has_value());

    cache.set_perceptual_state(touched, PerceptualState::Attempting);
    CHECK(cache.get(touched)->perceptual_state == PerceptualState::Attempting);
    CHECK(cache.row_count() == 1);
    CHECK(cache.clear());
    CHECK(cache.row_count() == 0);
}

TEST_CASE("cache persists across reopen and migration is idempotent") {
    test::TempDir tmp;
    const auto db = tmp.path() / L"media_cache.db";
    FileEntry f;
    f.path = L"C:\\x\\y.mp4";
    f.size = 5;
    f.mtime = 6;
    {
        auto c = MediaCache::open(db);
        REQUIRE(c.ok());
        c.value()->put_quick_hash(f, 99);
    }
    {
        auto c = MediaCache::open(db);
        REQUIRE(c.ok());
        CHECK(*c.value()->get(f)->quick_hash == 99);
    }
    sqlite3* raw = nullptr;
    REQUIRE(sqlite3_open(dvexo::narrow(db.wstring()).c_str(), &raw) == SQLITE_OK);
    CHECK(migrate_cache_schema(raw).ok());
    // v1 -> v2: hashes stay, picture signatures (duration 0) are computed again.
    sqlite3_exec(raw, "UPDATE schema_version SET version = 1; UPDATE media SET p_state = 1", nullptr, nullptr, nullptr);
    CHECK(migrate_cache_schema(raw).ok());
    const auto one = [&](const char* sql) {
        int v = -1;
        sqlite3_exec(raw, sql, [](void* p, int, char** c, char**) { *static_cast<int*>(p) = std::atoi(c[0]); return 0; }, &v, nullptr);
        return v;
    };
    CHECK(one("SELECT count(*) FROM schema_version") == 1);
    CHECK(one("SELECT version FROM schema_version") == kCacheSchemaVersion);
    CHECK(one("SELECT p_state FROM media") == 0);
    CHECK(one("SELECT quick_hash FROM media") == 99);
    sqlite3_exec(raw, "UPDATE schema_version SET version = 999", nullptr, nullptr, nullptr);
    CHECK_FALSE(migrate_cache_schema(raw).ok()); // newer DB is refused, not clobbered
    sqlite3_close(raw);
}
