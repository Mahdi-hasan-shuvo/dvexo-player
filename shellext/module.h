#pragma once
// DLL-wide state: the module handle (set once in DllMain) and the COM lock count.
// This is the only global state in thumbhost.dll.
#include <string>

#include <windows.h>

namespace dvexo::shellext {

HMODULE module_handle();
void module_add_ref();
void module_release();
long module_ref_count();

// Full path of thumbhost.dll (long-path safe).
std::wstring module_path();

} // namespace dvexo::shellext
