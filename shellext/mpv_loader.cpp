#include "mpv_loader.h"

#include "common/vulkan_loader.h"
#include "module.h"

#include <string>

// clang-format off
#include <windows.h>
#include <delayimp.h>  // needs windows.h first
// clang-format on

namespace dvexo::shellext {
namespace {

constexpr char kMpvDll[] = "libmpv-2.dll";

FARPROC WINAPI delay_hook(unsigned notify, PDelayLoadInfo info) {
    if (notify != dliNotePreLoadLibrary || _stricmp(info->szDll, kMpvDll) != 0) return nullptr;
    ensure_vulkan_loader(); // libmpv imports vulkan-1.dll
    std::wstring path = module_path();
    size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return nullptr;
    path.resize(slash + 1);
    path += L"libmpv-2.dll";
    HMODULE h = LoadLibraryExW(path.c_str(), nullptr,
                               LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    return reinterpret_cast<FARPROC>(h); // nullptr -> the helper reports the failure
}

// Only delay-load failures are swallowed; anything else keeps propagating.
int delay_filter(DWORD code) {
    return code == VcppException(ERROR_SEVERITY_ERROR, ERROR_MOD_NOT_FOUND) ||
                   code == VcppException(ERROR_SEVERITY_ERROR, ERROR_PROC_NOT_FOUND)
               ? EXCEPTION_EXECUTE_HANDLER
               : EXCEPTION_CONTINUE_SEARCH;
}

bool load_all_imports() {
    __try {
        return SUCCEEDED(__HrLoadAllImportsForDll(kMpvDll));
    } __except (delay_filter(GetExceptionCode())) {
        return false;
    }
}

} // namespace

bool ensure_libmpv_loaded() {
    return load_all_imports();
}

} // namespace dvexo::shellext

// Read by the MSVC delay-load helper (delayimp.lib). Constant: not mutable state.
extern "C" const PfnDliHook __pfnDliNotifyHook2 = dvexo::shellext::delay_hook;
