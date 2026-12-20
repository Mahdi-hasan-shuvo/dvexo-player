#pragma once
// Per-user (HKCU\Software\Classes) COM + thumbnail-handler registration.
// The installer calls DllInstall(TRUE, L"user") or regsvr32 /n /i:user thumbhost.dll.
#include <windows.h>

namespace dvexo::shellext {

HRESULT register_per_user();
HRESULT unregister_per_user();

} // namespace dvexo::shellext
