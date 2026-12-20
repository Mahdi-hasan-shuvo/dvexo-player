#include "platform/single_instance.h"

#include <doctest/doctest.h>
#include <format>

using namespace dvexo::platform;

namespace {

std::wstring unique_name(const wchar_t* tag) {
    return std::format(L"Local\\DvexoPlayerTest-{}-{}-{}", tag, GetCurrentProcessId(), GetTickCount64());
}

// Bengali sample: "বাংলা ছবি.mkv"
const std::wstring kBangla =
    L"C:\\\u09ad\u09bf\u09a1\u09bf\u0993\\\u09ac\u09be\u0982\u09b2\u09be \u099b\u09ac\u09bf.mkv";

std::vector<std::wstring> g_received;

LRESULT CALLBACK test_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COPYDATA) {
        if (auto files = decode_copydata(reinterpret_cast<const COPYDATASTRUCT*>(lp))) {
            g_received = *files;
            return TRUE;
        }
        return FALSE;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

COPYDATASTRUCT make_cds(std::vector<unsigned char>& bytes) {
    COPYDATASTRUCT cds{};
    cds.dwData = kCopyDataOpenFiles;
    cds.cbData = static_cast<DWORD>(bytes.size());
    cds.lpData = bytes.data();
    return cds;
}

} // namespace

TEST_CASE("copydata round-trips Bangla, long and empty arguments") {
    const std::vector<std::wstring> args{kBangla, L"--fullscreen", L"", std::wstring(40000, L'x'),
                                         L"https://example.invalid/a.mp4"};
    auto bytes = encode_copydata(args);
    auto cds = make_cds(bytes);
    auto out = decode_copydata(&cds);
    REQUIRE(out.has_value());
    CHECK(*out == args);

    std::vector<unsigned char> none = encode_copydata({});
    auto cds0 = make_cds(none);
    auto out0 = decode_copydata(&cds0);
    REQUIRE(out0.has_value());
    CHECK(out0->empty());
}

TEST_CASE("copydata rejects malformed payloads") {
    auto bytes = encode_copydata({L"a.mkv", L"b.mkv"});
    auto good = make_cds(bytes);
    CHECK(decode_copydata(nullptr) == std::nullopt);

    auto wrong_tag = good;
    wrong_tag.dwData = 42;
    CHECK(decode_copydata(&wrong_tag) == std::nullopt);

    auto truncated = good;
    truncated.cbData -= 2; // last terminator missing
    CHECK(decode_copydata(&truncated) == std::nullopt);

    auto odd = good;
    odd.cbData -= 1;
    CHECK(decode_copydata(&odd) == std::nullopt);

    auto header_only = good;
    header_only.cbData = 8;
    CHECK(decode_copydata(&header_only) == std::nullopt);

    auto bad_magic = bytes;
    bad_magic[0] ^= 0xFF;
    auto cds_magic = make_cds(bad_magic);
    CHECK(decode_copydata(&cds_magic) == std::nullopt);

    auto extra = bytes; // count says 2 but 3 strings follow
    extra.push_back('c');
    extra.push_back(0);
    extra.push_back(0);
    extra.push_back(0);
    auto cds_extra = make_cds(extra);
    CHECK(decode_copydata(&cds_extra) == std::nullopt);

    auto huge = bytes; // count field absurdly large
    huge[8] = 0xFF;
    huge[9] = 0xFF;
    huge[10] = 0xFF;
    huge[11] = 0x7F;
    auto cds_huge = make_cds(huge);
    CHECK(decode_copydata(&cds_huge) == std::nullopt);
}

TEST_CASE("only the first SingleInstance with a name becomes primary") {
    const std::wstring name = unique_name(L"mutex");
    {
        SingleInstance first(name);
        CHECK(first.try_become_primary());
        CHECK(first.try_become_primary()); // idempotent

        SingleInstance second(name);
        CHECK_FALSE(second.try_become_primary());
        CHECK_FALSE(second.is_primary());

        SingleInstance other(unique_name(L"other"));
        CHECK(other.try_become_primary());

        SingleInstance moved(std::move(first));
        CHECK(moved.is_primary());
    }
    SingleInstance after(name); // all handles closed: the next launch wins
    CHECK(after.try_become_primary());
}

TEST_CASE("default instance name is per user and in the Local namespace") {
    const auto n = default_instance_name();
    CHECK(n.starts_with(L"Local\\DvexoPlayer-S-1-"));
}

TEST_CASE("forward_to_primary delivers absolute paths to the primary window") {
    const std::wstring cls = std::format(L"DvexoPlayerTest.Window.{}", GetCurrentProcessId());
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = test_wndproc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls.c_str();
    REQUIRE(RegisterClassExW(&wc));
    HWND hwnd =
        CreateWindowExW(0, cls.c_str(), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    REQUIRE(hwnd);

    g_received.clear();
    const std::vector<std::wstring> args{L"relative \u09ac\u09be\u0982\u09b2\u09be.mp4", kBangla, L"--pause"};
    CHECK(forward_to_primary(args, 1000, cls.c_str()));
    REQUIRE(g_received.size() == 3);
    wchar_t cwd[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, cwd);
    std::wstring expected = cwd;
    if (!expected.ends_with(L'\\')) expected += L'\\';
    CHECK(g_received[0] == expected + L"relative \u09ac\u09be\u0982\u09b2\u09be.mp4");
    CHECK(g_received[1] == kBangla);
    CHECK(g_received[2] == L"--pause");

    DestroyWindow(hwnd);
    UnregisterClassW(cls.c_str(), wc.hInstance);
}

TEST_CASE("forward_to_primary gives up when no primary window exists") {
    const auto start = GetTickCount64();
    CHECK_FALSE(forward_to_primary({L"x.mkv"}, 150, L"DvexoPlayerTest.NoSuchWindow"));
    const auto elapsed = GetTickCount64() - start;
    CHECK(elapsed >= 100);
    CHECK(elapsed < 2000);
}
