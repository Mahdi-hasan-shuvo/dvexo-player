#include "common/paths.h"
#include "dupes/duplicate_finder.h"
#include "dupes/hashing.h"
#include "dupes/media_kind.h"
#include "test_util.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <set>

using namespace dvexo;
using namespace dvexo::dupes;

static std::set<std::set<std::wstring>> names(const std::vector<FileEntry>& files,
                                              const std::vector<std::vector<size_t>>& groups) {
    std::set<std::set<std::wstring>> out;
    for (const auto& g : groups) {
        std::set<std::wstring> s;
        for (size_t i : g)
            s.insert(files[i].path.filename().wstring());
        out.insert(s);
    }
    return out;
}

TEST_CASE("quick and full hash") {
    test::TempDir tmp;
    const auto a = tmp.path() / L"a.bin";
    const auto b = tmp.path() / L"b.bin";
    const auto c = tmp.path() / L"c.bin";
    const auto z = tmp.path() / L"zero.bin";
    std::string data = test::random_bytes(500'000, 1);
    test::write_file(a, data);
    test::write_file(b, data);
    data[250'000] ^= 1; // differs only in the middle: quick hash equal, full hash different
    test::write_file(c, data);
    test::write_file(z, "");
    CHECK(quick_hash(a).value() == quick_hash(b).value());
    CHECK(quick_hash(a).value() == quick_hash(c).value());
    CHECK(full_hash(a).value() == full_hash(b).value());
    CHECK_FALSE(full_hash(a).value() == full_hash(c).value());
    CHECK(quick_hash(z).ok());
    CHECK(full_hash(z).ok());
    CHECK_FALSE(quick_hash(tmp.path() / L"missing.bin").ok());
}

TEST_CASE("exact pipeline on temp files") {
    test::TempDir tmp;
    const auto& d = tmp.path();
    const std::string big = test::random_bytes(300'000, 2);
    std::string big2 = big;
    big2[150'000] ^= 0x55; // same size, same head/tail, different content
    test::write_file(d / L"one.mp4", big);
    test::write_file(d / L"copy of one.mp4", big);
    test::write_file(d / L"\u09AC\u09BE\u0982\u09B2\u09BE \u09AD\u09BF\u09A1\u09BF\u0993.mp4",
                     big); // বাংলা ভিডিও
    test::write_file(d / L"tampered.mp4", big2);
    test::write_file(d / L"same-bytes-other-family.mp3", big); // different extension family: not grouped
    test::write_file(d / L"small1.jpg", "hello");
    test::write_file(d / L"small2.jpg", "hello");
    test::write_file(d / L"small3.jpg", "hellp");

    // Long path (> MAX_PATH) copy of `big`.
    std::wstring deep = paths::long_path(d);
    if (!deep.starts_with(L"\\\\?\\")) deep = L"\\\\?\\" + deep;
    for (int i = 0; i < 6; ++i) {
        deep += L"\\" + std::wstring(50, static_cast<wchar_t>(L'a' + i));
        CreateDirectoryW(deep.c_str(), nullptr);
    }
    const std::wstring long_file = deep + L"\\long copy.mp4";
    REQUIRE(test::write_file_win32(long_file, big));

    ScanOptions so;
    so.roots = {d};
    auto listing = enumerate_files(so);
    CHECK(listing.files.size() == 9);
    auto groups = find_exact_groups(listing.files, nullptr, 2, nullptr, {});
    auto got = names(listing.files, groups);
    std::set<std::set<std::wstring>> want = {
        {L"one.mp4", L"copy of one.mp4", L"\u09AC\u09BE\u0982\u09B2\u09BE \u09AD\u09BF\u09A1\u09BF\u0993.mp4",
         L"long copy.mp4"},
        {L"small1.jpg", L"small2.jpg"}};
    CHECK(got == want);
}

TEST_CASE("zero-byte files are never reported") {
    test::TempDir tmp;
    test::write_file(tmp.path() / L"e1.mp4", "");
    test::write_file(tmp.path() / L"e2.mp4", "");
    ScanOptions so;
    so.roots = {tmp.path()};
    so.min_size = 0;
    auto listing = enumerate_files(so);
    CHECK(listing.files.empty());
}

TEST_CASE("cancel stops the exact stage") {
    test::TempDir tmp;
    const std::string data = test::random_bytes(200'000, 3);
    for (int i = 0; i < 4; ++i)
        test::write_file(tmp.path() / (L"f" + std::to_wstring(i) + L".mkv"), data);
    ScanOptions so;
    so.roots = {tmp.path()};
    auto listing = enumerate_files(so);
    ScanControl c;
    c.cancel();
    CHECK(find_exact_groups(listing.files, nullptr, 1, &c, {}).empty());
}
