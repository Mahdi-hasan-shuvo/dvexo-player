#include "core/playlist.h"

#include <doctest/doctest.h>

#include <fstream>

#include <windows.h>

using dvexo::core::Playlist;
using dvexo::core::RepeatMode;
namespace fs = std::filesystem;

static std::vector<fs::path> abc() { return {L"a.mp4", L"b.mp4", L"c.mp4"}; }

TEST_CASE("playlist next/previous without repeat") {
    Playlist p;
    p.set_items(abc(), 0);
    CHECK(p.next(false) == 1u);
    CHECK(p.next(false) == 2u);
    CHECK_FALSE(p.next(false).has_value());
    CHECK(*p.current_index() == 2);
    CHECK(p.previous() == 1u);
}

TEST_CASE("playlist repeat modes") {
    Playlist p;
    p.set_items(abc(), 2);
    p.set_repeat(RepeatMode::All);
    CHECK(p.next(false) == 0u);
    p.set_repeat(RepeatMode::One);
    CHECK(p.next(false) == 0u);   // auto-advance repeats the same item
    CHECK(p.next(true) == 1u);    // user "next" moves on
}

TEST_CASE("playlist shuffle visits every item once, current first") {
    Playlist p;
    std::vector<fs::path> items;
    for (int i = 0; i < 20; ++i) items.push_back(std::to_wstring(i));
    p.set_items(items, 7);
    p.set_shuffle(true, 1234);
    std::vector<bool> seen(20, false);
    seen[7] = true;
    for (int i = 0; i < 19; ++i) {
        auto n = p.next(false);
        REQUIRE(n.has_value());
        CHECK_FALSE(seen[*n]);
        seen[*n] = true;
    }
    CHECK_FALSE(p.next(false).has_value());
}

TEST_CASE("playlist move keeps current item") {
    Playlist p;
    p.set_items(abc(), 0);  // current = a
    p.move(0, 2);           // b c a
    CHECK(p.items()[2] == fs::path(L"a.mp4"));
    CHECK(*p.current_index() == 2);
    p.move(1, 0);  // c b a
    CHECK(p.items()[0] == fs::path(L"c.mp4"));
    CHECK(*p.current_index() == 2);
}

TEST_CASE("playlist insert_next and remove") {
    Playlist p;
    p.set_items(abc(), 0);
    p.insert_next(L"q.mp4");
    CHECK(p.next(false) == 1u);
    CHECK(*p.current() == fs::path(L"q.mp4"));
    p.remove(1);
    CHECK(*p.current() == fs::path(L"b.mp4"));
    p.remove(0);
    CHECK(*p.current() == fs::path(L"b.mp4"));
    CHECK(p.size() == 2);
}

TEST_CASE("folder playlist: natural order, filter, Bangla names") {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    fs::path dir = fs::path(tmp) / L"dvexo_pl_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    for (auto n : {L"ep10.mp4", L"ep2.mp4", L"\u09AC\u09BE\u0982\u09B2\u09BE.mkv", L"notes.txt", L"ep1.mp4"})
        std::ofstream(dir / n) << "x";
    auto accept = [](const fs::path& f) { return f.extension() != L".txt"; };
    auto p = Playlist::from_folder(dir / L"ep2.mp4", accept);
    // URLs stay exactly as typed.
    CHECK(Playlist::from_folder(L"https://example.com/a.mp4", accept).current()->wstring() == L"https://example.com/a.mp4");
    // Forward slashes name the same file: no duplicate entry.
    CHECK(Playlist::from_folder((dir / L"ep2.mp4").generic_wstring(), accept).size() == p.size());
    REQUIRE(p.size() == 4);
    CHECK(p.items()[0].filename() == L"ep1.mp4");
    CHECK(p.items()[1].filename() == L"ep2.mp4");
    CHECK(p.items()[2].filename() == L"ep10.mp4");
    CHECK(*p.current_index() == 1);
    fs::remove_all(dir);
}
