#include "platform/crash_handler.h"

#include <doctest/doctest.h>
#include <format>

using namespace dvexo::platform;

namespace {

struct TempDir {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        std::format(L"dvexo-crash-test-{}-{}", GetCurrentProcessId(), GetTickCount64());
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

int count_dumps(const std::filesystem::path& dir) {
    int n = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir))
        if (e.path().extension() == L".dmp") ++n;
    return n;
}

// The filter receives real EXCEPTION_POINTERS, like the unhandled-exception path does.
std::optional<std::filesystem::path> g_dump;
const std::filesystem::path* g_dir = nullptr;
DWORD g_error = 0;

int dump_filter(EXCEPTION_POINTERS* ep) {
    g_dump = write_minidump(ep, GetCurrentThreadId(), *g_dir, L"seh");
    g_error = GetLastError();
    return EXCEPTION_EXECUTE_HANDLER;
}

void raise_and_dump() {
    __try {
        RaiseException(0xE0D5BEEF, 0, 0, nullptr);
    } __except (dump_filter(GetExceptionInformation())) {
    }
}

} // namespace

TEST_CASE("write_minidump writes a dump and a marker without crashing") {
    TempDir tmp;
    auto dump = write_minidump(nullptr, GetCurrentThreadId(), tmp.path, L"test");
    REQUIRE(dump.has_value());
    CHECK(std::filesystem::exists(*dump));
    CHECK(std::filesystem::file_size(*dump) > 1024);

    // Minidump files start with "MDMP".
    std::FILE* f = nullptr;
    REQUIRE(_wfopen_s(&f, dump->c_str(), L"rb") == 0);
    char sig[4]{};
    std::fread(sig, 1, 4, f);
    std::fclose(f);
    CHECK(std::string(sig, 4) == "MDMP");

    auto marker = take_crash_marker(tmp.path);
    REQUIRE(marker.has_value());
    CHECK(*marker == *dump);
    CHECK_FALSE(take_crash_marker(tmp.path).has_value()); // one-shot
}

TEST_CASE("write_minidump records an exception context") {
    TempDir tmp;
    g_dir = &tmp.path;
    g_dump.reset();
    raise_and_dump();
    REQUIRE_MESSAGE(g_dump.has_value(), "last error ", g_error);
    CHECK(std::filesystem::file_size(*g_dump) > 1024);
}

TEST_CASE("only the newest `keep` dumps per prefix are kept") {
    TempDir tmp;
    for (int i = 0; i < 7; ++i) {
        REQUIRE(write_minidump(nullptr, GetCurrentThreadId(), tmp.path, L"prune", 5).has_value());
        Sleep(2); // distinct millisecond timestamps in the names
    }
    CHECK(count_dumps(tmp.path) == 5);
    // A different prefix is pruned separately.
    REQUIRE(write_minidump(nullptr, GetCurrentThreadId(), tmp.path, L"worker", 5).has_value());
    CHECK(count_dumps(tmp.path) == 6);
}

TEST_CASE("Bangla folder names work for the crash folder") {
    TempDir tmp;
    const auto dir = tmp.path / L"\u0995\u09cd\u09b0\u09cd\u09af\u09be\u09b6";
    auto dump = write_minidump(nullptr, GetCurrentThreadId(), dir, L"bn");
    REQUIRE(dump.has_value());
    auto marker = take_crash_marker(dir);
    REQUIRE(marker.has_value());
    CHECK(*marker == *dump);
}
