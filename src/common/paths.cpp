#include "common/paths.h"

#include <mutex>

#include <windows.h>
#include <shlobj.h>

namespace dvexo::paths {
namespace {

std::filesystem::path g_override;
std::mutex g_mu;

std::filesystem::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    std::filesystem::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &raw))) out = raw;
    CoTaskMemFree(raw);
    return out;
}

std::filesystem::path ensure(std::filesystem::path p) {
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    return p;
}

} // namespace

std::filesystem::path exe_dir() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&exe_dir), &self);
    std::wstring buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(self, buf.data(), static_cast<DWORD>(buf.size()));
    buf.resize(n);
    return std::filesystem::path(buf).parent_path();
}

bool is_portable() {
    static const bool portable = std::filesystem::exists(exe_dir() / L"portable.flag");
    return portable;
}

void set_root_override(const std::filesystem::path& root) {
    std::lock_guard lock(g_mu);
    g_override = root;
}

std::filesystem::path settings_dir() {
    {
        std::lock_guard lock(g_mu);
        if (!g_override.empty()) return ensure(g_override / L"settings");
    }
    if (is_portable()) return ensure(exe_dir() / L"data");
    return ensure(known_folder(FOLDERID_RoamingAppData) / L"DvexoPlayer");
}

std::filesystem::path cache_dir() {
    {
        std::lock_guard lock(g_mu);
        if (!g_override.empty()) return ensure(g_override / L"cache");
    }
    if (is_portable()) return ensure(exe_dir() / L"data" / L"cache");
    return ensure(known_folder(FOLDERID_LocalAppData) / L"DvexoPlayer");
}

std::filesystem::path log_dir() { return ensure(cache_dir() / L"logs"); }

std::wstring long_path(const std::filesystem::path& p) {
    std::wstring s = p.wstring();
    if (s.size() < MAX_PATH - 12 || s.starts_with(LR"(\\?\)")) return s;
    if (s.starts_with(LR"(\\)")) return LR"(\\?\UNC\)" + s.substr(2);
    return LR"(\\?\)" + s;
}

} // namespace dvexo::paths
