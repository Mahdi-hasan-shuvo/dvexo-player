#include "common/vulkan_loader.h"

#include <string>

#include <windows.h>

namespace dvexo {
namespace {

// Folder of the module this code is linked into (player.exe, worker.exe or thumbhost.dll).
std::wstring own_dir() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&own_dir), &self);
    std::wstring p(32768, L'\0');
    p.resize(GetModuleFileNameW(self, p.data(), static_cast<DWORD>(p.size())));
    const size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1);
}

}  // namespace

bool ensure_vulkan_loader() {
    if (GetModuleHandleW(L"vulkan-1.dll")) return true;
    // The system copy matches the installed driver, so it always wins. The handle is kept on purpose.
    wchar_t skip[4];
    const bool force_bundled = GetEnvironmentVariableW(L"DVEXO_BUNDLED_VULKAN", skip, 4) > 0;  // tests
    if (!force_bundled && LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return true;
    return LoadLibraryExW((own_dir() + L"vulkan\\vulkan-1.dll").c_str(), nullptr,
                          LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32) != nullptr;
}

}  // namespace dvexo
