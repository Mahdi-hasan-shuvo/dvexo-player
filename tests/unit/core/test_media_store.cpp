#include "core/media_store.h"

#include <doctest/doctest.h>

#include <windows.h>

using dvexo::core::MediaStore;
namespace fs = std::filesystem;

static fs::path temp_db(const wchar_t* name) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    fs::path p = fs::path(tmp) / name;
    fs::remove(p);
    fs::remove(p.wstring() + L"-wal");
    fs::remove(p.wstring() + L"-shm");
    return p;
}

TEST_CASE("resume rules") {
    CHECK_FALSE(MediaStore::worth_resuming(5, 3600));
    CHECK(MediaStore::worth_resuming(120, 3600));
    CHECK_FALSE(MediaStore::worth_resuming(3500, 3600));
    CHECK_FALSE(MediaStore::worth_resuming(20, 40));
}

TEST_CASE("resume positions are case-insensitive per path and survive reopen") {
    auto db = temp_db(L"dvexo_store_test.db");
    const fs::path f = L"C:\\Videos\\\u09AC\u09BE\u0982\u09B2\u09BE.mkv";
    {
        MediaStore s(db);
        s.save_position(f, 125.5, 3600);
        CHECK(s.load_position(L"c:\\videos\\\u09AC\u09BE\u0982\u09B2\u09BE.MKV").value_or(0) == doctest::Approx(125.5));
        s.save_position(f, 3590, 3600);  // near the end → forgotten
        CHECK_FALSE(s.load_position(f).has_value());
        s.save_position(f, 300, 3600);
    }
    MediaStore again(db);
    CHECK(again.load_position(f).value_or(0) == doctest::Approx(300));
}

TEST_CASE("recents and bookmarks") {
    auto db = temp_db(L"dvexo_store_test2.db");
    MediaStore s(db);
    s.add_recent(L"C:\\a.mp4");
    Sleep(1100);
    s.add_recent(L"C:\\b.mp4");
    auto r = s.recents();
    REQUIRE(r.size() == 2);
    CHECK(r[0].path == fs::path(L"C:\\b.mp4"));
    s.add_recent(L"C:\\A.MP4");  // same key, moves to top
    CHECK(s.recents().size() == 2);
    auto id = s.add_bookmark(L"C:\\a.mp4", 42.0, "intro \xe0\xa6\x95");
    CHECK(id > 0);
    s.add_bookmark(L"C:\\a.mp4", 10.0, "");
    auto bm = s.bookmarks(L"C:\\a.mp4");
    REQUIRE(bm.size() == 2);
    CHECK(bm[0].time == doctest::Approx(10.0));
    s.remove_bookmark(id);
    CHECK(s.bookmarks(L"C:\\a.mp4").size() == 1);
    // Settings > History > Clear: recents and positions go, bookmarks stay.
    s.save_position(L"C:\\a.mp4", 100, 1000);
    CHECK(s.load_position(L"C:\\a.mp4").has_value());
    CHECK(s.clear_history());
    CHECK(s.recents().empty());
    CHECK(!s.load_position(L"C:\\a.mp4").has_value());
    CHECK(s.bookmarks(L"C:\\a.mp4").size() == 1);
}
