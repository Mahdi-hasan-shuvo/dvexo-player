#include "dupes/scanner.h"
#include "test_util.h"

#include <atomic>
#include <doctest/doctest.h>
#include <set>
#include <thread>

using namespace dvexo;
using namespace dvexo::dupes;

static std::set<std::wstring> names(const ScanListing& l) {
    std::set<std::wstring> s;
    for (const auto& f : l.files)
        s.insert(f.path.filename().wstring());
    return s;
}

TEST_CASE("scanner: excludes, min size, type toggles, subfolders") {
    test::TempDir tmp;
    const auto& d = tmp.path();
    test::write_file(d / L"a.mp4", std::string(1000, 'a'));
    test::write_file(d / L"tiny.mp4", "x");
    test::write_file(d / L"pic.png", std::string(1000, 'p'));
    test::write_file(d / L"song.flac", std::string(1000, 's'));
    test::write_file(d / L"doc.txt", std::string(1000, 't'));
    test::write_file(d / L"sub" / L"b.mkv", std::string(1000, 'b'));
    test::write_file(d / L"skip" / L"c.mkv", std::string(1000, 'c'));
    test::write_file(d / L"skip" / L"deeper" / L"d.mkv", std::string(1000, 'd'));

    ScanOptions o;
    o.roots = {d};
    o.exclude = {d / L"SKIP\\"}; // case and trailing slash do not matter
    o.min_size = 10;
    CHECK(names(enumerate_files(o)) == std::set<std::wstring>{L"a.mp4", L"pic.png", L"song.flac", L"b.mkv"});

    o.include_subfolders = false;
    o.images = false;
    o.audio = false;
    CHECK(names(enumerate_files(o)) == std::set<std::wstring>{L"a.mp4"});

    o.include_subfolders = true;
    o.exclude.clear();
    o.videos = o.images = o.audio = false;
    o.other = true;
    o.min_size = 1;
    CHECK(names(enumerate_files(o)) == std::set<std::wstring>{L"doc.txt"});
}

TEST_CASE("scanner: junction loops are not followed, missing roots are reported") {
    test::TempDir tmp;
    const auto& d = tmp.path();
    test::write_file(d / L"real" / L"v.mp4", std::string(100, 'v'));
    std::error_code ec;
    // A directory symlink back to the root would loop forever if followed (needs dev mode/admin;
    // skip silently when not allowed).
    std::filesystem::create_directory_symlink(d, d / L"real" / L"loop", ec);
    ScanOptions o;
    o.roots = {d, d / L"does-not-exist"};
    auto l = enumerate_files(o);
    CHECK(names(l) == std::set<std::wstring>{L"v.mp4"});
    CHECK(l.files.size() == 1);
    CHECK(l.skipped.size() == 1);
}

TEST_CASE("scanner: cancel") {
    test::TempDir tmp;
    test::write_file(tmp.path() / L"a.mp4", "abc");
    ScanControl c;
    c.cancel();
    ScanOptions o;
    o.roots = {tmp.path()};
    auto l = enumerate_files(o, &c);
    CHECK(l.cancelled);
    CHECK(l.files.empty());
}

TEST_CASE("scan control: pause blocks checkpoint until resume") {
    ScanControl c;
    c.pause();
    std::atomic<bool> passed{false};
    std::jthread t([&] {
        c.checkpoint();
        passed = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK_FALSE(passed.load());
    c.resume();
    t.join();
    CHECK(passed.load());
}

TEST_CASE("scanner: the Recycle Bin is never scanned") {
    test::TempDir tmp;
    std::filesystem::create_directories(tmp.path() / L"$Recycle.Bin" / L"S-1-5-21");
    test::write_file(tmp.path() / L"$Recycle.Bin" / L"S-1-5-21" / L"$RABC.jpg", "abc");
    test::write_file(tmp.path() / L"a.jpg", "abc");
    ScanOptions o;
    o.roots = {tmp.path()};
    CHECK(names(enumerate_files(o)) == std::set<std::wstring>{L"a.jpg"});
    o.roots = {tmp.path() / L"$Recycle.Bin"}; // not even when chosen directly
    CHECK(enumerate_files(o).files.empty());
}
