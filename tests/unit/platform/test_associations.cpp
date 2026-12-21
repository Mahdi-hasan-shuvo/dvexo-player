// Registers into a scratch key (HKCU\Software\DvexoPlayerTest-<pid>\...), never the real
// HKCU\Software\Classes, and deletes the scratch key afterwards.
#include "common/strings.h"
#include "platform/associations.h"

#include <doctest/doctest.h>
#include <format>
#include <optional>
#include <set>
#include <string>

using namespace dvexo::platform;

namespace {

struct Scratch {
    std::wstring root_key = std::format(L"Software\\DvexoPlayerTest-{}", GetCurrentProcessId());
    RegistryTarget target{HKEY_CURRENT_USER, root_key + L"\\", false};
    Scratch() { RegDeleteTreeW(HKEY_CURRENT_USER, root_key.c_str()); }
    ~Scratch() {
        RegDeleteTreeW(HKEY_CURRENT_USER, root_key.c_str());
        RegDeleteKeyW(HKEY_CURRENT_USER, root_key.c_str());
    }
    std::wstring path(const std::wstring& rel) const { return target.prefix + rel; }
};

std::optional<std::wstring> get(const std::wstring& key, const wchar_t* name) {
    wchar_t buf[2048];
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &size) !=
        ERROR_SUCCESS)
        return std::nullopt;
    return std::wstring(buf);
}

void put(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    REQUIRE(RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(),
                            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
}

bool key_exists(const std::wstring& key) {
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &h) != ERROR_SUCCESS) return false;
    RegCloseKey(h);
    return true;
}

// Every key and value below `key`, as "sub\path" and "sub\path=name" strings.
void collect(HKEY parent, const std::wstring& rel, std::set<std::wstring>& out) {
    HKEY h = nullptr;
    if (RegOpenKeyExW(parent, rel.c_str(), 0, KEY_READ, &h) != ERROR_SUCCESS) return;
    wchar_t name[512];
    for (DWORD i = 0;; ++i) {
        DWORD n = 512;
        if (RegEnumValueW(h, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out.insert(rel + L"=" + name);
    }
    std::set<std::wstring> subs;
    for (DWORD i = 0;; ++i) {
        DWORD n = 512;
        if (RegEnumKeyExW(h, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        subs.insert(name);
    }
    RegCloseKey(h);
    for (const auto& s : subs) {
        out.insert(rel + L"\\" + s);
        collect(parent, rel + L"\\" + s, out);
    }
}

const std::filesystem::path kExe =
    L"C:\\Program Files\\DVEXO \u09aa\u09cd\u09b2\u09c7\u09df\u09be\u09b0\\player.exe";

} // namespace

TEST_CASE("register_app writes ProgIDs, OpenWithProgids, Capabilities and RegisteredApplications") {
    Scratch s;
    REQUIRE(register_app({kExe, {MediaFamily::Video, MediaFamily::Audio}}, s.target).ok());

    const std::wstring classes = s.path(L"Software\\Classes\\");
    CHECK(get(classes + L"DvexoPlayer.Video\\shell\\open\\command", nullptr) ==
          L"\"" + kExe.wstring() + L"\" \"%1\"");
    CHECK(get(classes + L"DvexoPlayer.Video", L"FriendlyTypeName") == L"DVEXO Video");
    CHECK(get(classes + L"DvexoPlayer.Audio\\DefaultIcon", nullptr) == L"\"" + kExe.wstring() + L"\",0");
    CHECK_FALSE(key_exists(classes + L"DvexoPlayer.Image")); // not selected

    for (auto ext : kVideoExtensions)
        CHECK(get(classes + L"." + std::wstring(ext) + L"\\OpenWithProgids", L"DvexoPlayer.Video") == L"");
    CHECK_FALSE(key_exists(classes + L".png"));

    const std::wstring caps = s.path(kCapabilitiesPath);
    CHECK(get(caps, L"ApplicationName") == kRegisteredAppName);
    CHECK(get(caps + L"\\FileAssociations", L".mkv") == L"DvexoPlayer.Video");
    CHECK(get(caps + L"\\FileAssociations", L".flac") == L"DvexoPlayer.Audio");
    CHECK_FALSE(get(caps + L"\\FileAssociations", L".jpg").has_value());
    CHECK(get(s.path(L"Software\\RegisteredApplications"), kRegisteredAppName) == caps);

    SUBCASE("re-registering with fewer families removes the dropped family") {
        REQUIRE(register_app({kExe, {MediaFamily::Video}}, s.target).ok());
        CHECK_FALSE(key_exists(classes + L"DvexoPlayer.Audio"));
        CHECK_FALSE(key_exists(classes + L".flac"));
        CHECK_FALSE(get(caps + L"\\FileAssociations", L".flac").has_value());
        CHECK(get(caps + L"\\FileAssociations", L".mkv") == L"DvexoPlayer.Video");
    }
}

TEST_CASE("register never touches the extension default; unregister leaves only other apps' data") {
    Scratch s;
    const std::wstring classes = s.path(L"Software\\Classes\\");
    // Another player already owns .mkv and lists itself in OpenWithProgids.
    put(classes + L".mkv", nullptr, L"VLC.mkv");
    put(classes + L".mkv\\OpenWithProgids", L"VLC.mkv", L"");
    put(classes + L".mkv", L"PerceivedType", L"video");

    REQUIRE(register_app({kExe}, s.target).ok());
    CHECK(get(classes + L".mkv", nullptr) == L"VLC.mkv");
    CHECK(get(classes + L".mkv\\OpenWithProgids", L"VLC.mkv") == L"");
    CHECK(get(classes + L".mkv\\OpenWithProgids", L"DvexoPlayer.Video") == L"");

    REQUIRE(unregister_app(s.target).ok());

    std::set<std::wstring> left;
    collect(HKEY_CURRENT_USER, s.root_key, left);
    const std::wstring r = s.root_key;
    const std::wstring mkv = r + L"\\Software\\Classes\\.mkv";
    // Only the pre-existing data survives (plus the parent keys leading to it).
    const std::set<std::wstring> expected{
        r + L"\\Software",
        r + L"\\Software\\Classes",
        mkv,
        mkv + L"=",
        mkv + L"=PerceivedType",
        mkv + L"\\OpenWithProgids",
        mkv + L"\\OpenWithProgids=VLC.mkv",
    };
    CHECK(left == expected);
    for (const auto& k : left)
        CHECK_MESSAGE(expected.count(k) == 1, "leftover: " << dvexo::narrow(k));
}

TEST_CASE("is_registered recognises only entries that open this exe") {
    Scratch s;
    CHECK_FALSE(is_registered(kExe, s.target));
    REQUIRE(register_app({kExe, {MediaFamily::Audio}}, s.target).ok());
    CHECK(is_registered(kExe, s.target));
    CHECK_FALSE(is_registered(L"D:\\Portable\\player.exe", s.target));
    REQUIRE(unregister_app(s.target).ok());
    CHECK_FALSE(is_registered(kExe, s.target));
}

TEST_CASE("unregister on a clean target is a no-op") {
    Scratch s;
    CHECK(unregister_app(s.target).ok());
    std::set<std::wstring> left;
    collect(HKEY_CURRENT_USER, s.root_key, left);
    CHECK(left.empty());
}

TEST_CASE("register rejects a relative exe path") {
    Scratch s;
    CHECK_FALSE(register_app({L"player.exe"}, s.target).ok());
    CHECK_FALSE(key_exists(s.root_key));
}

TEST_CASE("is_default_for is read-only and returns a bool for unknown extensions") {
    CHECK_FALSE(is_default_for(L".dvexo-test-nonexistent"));
}
