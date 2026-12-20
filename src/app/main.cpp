// player.exe entry point: single instance, command line, message loop.
#include "app/main_window.h"

#include "common/log.h"
#include "common/strings.h"

#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windows.h>

namespace {

constexpr ULONG_PTR kCopyDataMagic = 0x44565850;  // 'DVXP'

dvexo::app::LaunchOptions parse_args() {
    dvexo::app::LaunchOptions o;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--perf-report" && i + 1 < argc) o.perf_report = argv[++i];
        else if (a == L"--perf-exit") o.perf_exit = true;
        else if (!a.starts_with(L"--")) o.files.emplace_back(a);
    }
    LocalFree(argv);
    return o;
}

// Returns true when another instance accepted our files (we should exit).
bool forward_to_running_instance(const dvexo::app::LaunchOptions& o) {
    HWND other = FindWindowW(dvexo::app::MainWindow::kClassName, nullptr);
    if (!other) return false;
    std::wstring payload;
    for (const auto& f : o.files) {
        std::error_code ec;
        auto abs = std::filesystem::absolute(f, ec);
        payload += (ec ? f : abs).wstring();
        payload.push_back(L'\0');
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(other, &pid);
    AllowSetForegroundWindow(pid);
    COPYDATASTRUCT cds{kCopyDataMagic, static_cast<DWORD>(payload.size() * sizeof(wchar_t)), payload.data()};
    DWORD_PTR result = 0;
    if (payload.empty()) {  // plain second launch: just bring the existing window forward
        if (IsIconic(other)) ShowWindowAsync(other, SW_RESTORE);
        SetForegroundWindow(other);
        return true;
    }
    return SendMessageTimeoutW(other, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds), SMTO_ABORTIFHUNG, 3000,
                               &result) != 0 &&
           result == TRUE;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int show_cmd) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    dvexo::log::init(L"player");
    auto options = parse_args();

    // Single instance: a per-session named mutex; later launches forward their files.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\DvexoPlayer.SingleInstance");
    const bool secondary = mutex && GetLastError() == ERROR_ALREADY_EXISTS;
    if (secondary && options.perf_report.empty()) {
        for (int attempt = 0; attempt < 20; ++attempt) {  // primary may still be creating its window
            if (forward_to_running_instance(options)) {
                CloseHandle(mutex);
                return 0;
            }
            Sleep(50);
        }
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SetCurrentProcessExplicitAppUserModelID(L"Dvexo.Player");

    int code = 1;
    {
        dvexo::app::MainWindow window(std::move(options));
        if (window.create(show_cmd)) {
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            code = static_cast<int>(msg.wParam);
        }
    }
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return code;
}
