#include "dupes/actions.h"
#include "test_util.h"

#include <doctest/doctest.h>
#include <fstream>
#include <sstream>

using namespace dvexo;
using namespace dvexo::dupes;

static std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

TEST_CASE("recycle: file created by the test goes to the Recycle Bin; locked and missing files fail") {
    test::TempDir tmp;
    const auto log = tmp.path() / L"logs" / L"dupes_actions.log";
    const auto victim =
        tmp.path() / L"\u09AE\u09C1\u099B\u09C7 \u09AB\u09C7\u09B2\u09C1\u09A8 dvexo-test.tmp";
    const auto locked = tmp.path() / L"locked.tmp";
    const auto readonly = tmp.path() / L"readonly.tmp";
    test::write_file(victim, "bye");
    test::write_file(locked, "busy");
    test::write_file(readonly, "ro");
    SetFileAttributesW(readonly.c_str(), FILE_ATTRIBUTE_READONLY);

    // Exclusive handle: no sharing at all.
    HANDLE h = CreateFileW(locked.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(h != INVALID_HANDLE_VALUE);
    auto res = recycle_files({victim, locked, readonly, tmp.path() / L"missing.tmp"}, log);
    CloseHandle(h);

    REQUIRE(res.size() == 4);
    CHECK(res[0].ok);
    CHECK_FALSE(std::filesystem::exists(victim));
    CHECK_FALSE(res[1].ok);
    CHECK(res[1].error.find("in use") != std::string::npos);
    CHECK(std::filesystem::exists(locked));
    CHECK_FALSE(res[2].ok);
    CHECK(std::filesystem::exists(readonly));
    CHECK_FALSE(res[3].ok);
    SetFileAttributesW(readonly.c_str(), FILE_ATTRIBUTE_NORMAL);

    const std::string text = read_all(log);
    CHECK(text.find("recycle") != std::string::npos);
    CHECK(text.find("dvexo-test.tmp\tok") != std::string::npos);
    CHECK(text.find("locked.tmp\tfailed") != std::string::npos);
}

TEST_CASE("move: no overwrite, name clash gets a suffix") {
    test::TempDir tmp;
    const auto log = tmp.path() / L"dupes_actions.log";
    const auto dest = tmp.path() / L"moved";
    test::write_file(tmp.path() / L"x.mp4", "1");
    test::write_file(tmp.path() / L"sub" / L"x.mp4", "2");
    test::write_file(dest / L"x.mp4", "existing");
    auto res = move_files({tmp.path() / L"x.mp4", tmp.path() / L"sub" / L"x.mp4"}, dest, log);
    REQUIRE(res.size() == 2);
    CHECK(res[0].ok);
    CHECK(res[1].ok);
    CHECK(res[0].destination.filename() == L"x (2).mp4");
    CHECK(res[1].destination.filename() == L"x (3).mp4");
    CHECK(read_all(dest / L"x.mp4") == "existing");
    CHECK(read_all(dest / L"x (2).mp4") == "1");
    CHECK(read_all(log).find("move") != std::string::npos);
}
