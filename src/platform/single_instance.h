#pragma once
// Single-instance support for player.exe.
//
// Startup:
//   if (!platform::try_become_primary()) {
//       if (platform::forward_to_primary(args, 2000)) return 0;   // the running window took the files
//       // else: primary is hung or still starting; open our own window anyway
//   }
// The main window must be created with class name kMainWindowClass and handle WM_COPYDATA:
//   case WM_COPYDATA:
//       if (auto files = platform::decode_copydata(reinterpret_cast<COPYDATASTRUCT*>(lp))) {
//           open(*files); platform::bring_to_front(hwnd); return TRUE;
//       }
//       break;
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

namespace dvexo::platform {

// Window class of player.exe's main window. forward_to_primary() searches for it among top-level
// windows and message-only windows of the current desktop.
inline constexpr wchar_t kMainWindowClass[] = L"DvexoPlayer.MainWindow";

// COPYDATASTRUCT::dwData tag for "open these files" requests.
inline constexpr ULONG_PTR kCopyDataOpenFiles = 0x44565831; // 'DVX1'

// Mutex Inno Setup's AppMutex waits on (fixed name, no per-user suffix), so setup can tell the user
// to close the player before upgrading or uninstalling. Held by hold_setup_mutex().
inline constexpr wchar_t kSetupMutexName[] = L"DvexoPlayer.AppMutex";

// "Local\DvexoPlayer-<user SID>". Local\ is per session; the SID separates users sharing a session
// (runas).
std::wstring default_instance_name();

// Owns the single-instance mutex. Movable, not copyable. Releasing it (destructor) lets the next
// launch become primary.
class SingleInstance {
public:
    explicit SingleInstance(std::wstring mutex_name = default_instance_name());
    ~SingleInstance();
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;
    SingleInstance(SingleInstance&& other) noexcept;
    SingleInstance& operator=(SingleInstance&& other) noexcept;

    // True when this object created the mutex (we are the first instance). Idempotent.
    bool try_become_primary();
    [[nodiscard]] bool is_primary() const { return primary_; }

private:
    std::wstring name_;
    HANDLE mutex_ = nullptr;
    bool primary_ = false;
};

// Process-wide convenience wrapper around a static SingleInstance with the default name.
bool try_become_primary();

// Creates kSetupMutexName for the lifetime of the process (handle intentionally leaked).
void hold_setup_mutex();

// Sends args (file paths, URLs, options) to the primary instance via WM_COPYDATA.
// Relative file paths are made absolute against our current directory first (the primary has a
// different one). Arguments starting with '-' and URLs ("scheme://") pass through unchanged.
// Retries until timeout_ms while the primary's window is not yet created. Calls
// AllowSetForegroundWindow(primary pid) so the primary may activate itself. Returns true when the
// primary answered TRUE.
bool forward_to_primary(const std::vector<std::wstring>& args, DWORD timeout_ms,
                        const wchar_t* window_class = kMainWindowClass);

// Payload layout: uint32 magic 'DVXP', uint32 version (1), uint32 count, then `count` UTF-16
// strings, each terminated by L'\0'. dwData must be kCopyDataOpenFiles.
std::vector<unsigned char> encode_copydata(const std::vector<std::wstring>& args);

// Validates and decodes a WM_COPYDATA payload. nullopt for anything malformed or foreign.
std::optional<std::vector<std::wstring>> decode_copydata(const COPYDATASTRUCT* cds);

// Restores (if minimized) and activates hwnd. Works when the sender called AllowSetForegroundWindow.
void bring_to_front(HWND hwnd);

} // namespace dvexo::platform
