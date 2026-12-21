// player.exe entry point: crash handler, single instance, command line, message loop.
#include "app/main_window.h"

#include "common/log.h"
#include "common/paths.h"
#include "platform/associations.h"
#include "platform/crash_handler.h"
#include "platform/jump_list.h"
#include "platform/single_instance.h"

#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

namespace {

struct Args {
    dvexo::app::LaunchOptions options;
    std::vector<std::wstring> raw;  // file/folder arguments, forwarded to a running instance
};

Args parse_args() {
    Args a;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        std::wstring s = argv[i];
        if (s == L"--data-root" && i + 1 < argc) {  // tests: own settings, cache, logs and worker
            a.options.data_root = std::filesystem::absolute(argv[++i]);
            dvexo::paths::set_root_override(a.options.data_root);
        } else if (s == L"--perf-report" && i + 1 < argc) a.options.perf_report = argv[++i];
        else if (s == L"--perf-exit") a.options.perf_exit = true;
        else if (s == L"--perf-full") a.options.perf_full = a.options.perf_exit = true;
        else if (!s.starts_with(L"--")) {
            // Absolute: a running instance has another current folder, and playlists compare full paths.
            std::filesystem::path p = s;
            if (s.find(L"://") == std::wstring::npos) {  // URLs go to mpv unchanged
                std::error_code ec;
                p = std::filesystem::absolute(s, ec);
                if (ec) p = s;
                p.make_preferred();
            }
            a.raw.push_back(p.wstring());
            a.options.files.push_back(std::move(p));
        }
    }
    LocalFree(argv);
    return a;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmd, int show_cmd) {
    if (std::wstring_view(cmd) == L"--unregister") {  // run by the uninstaller
        if (dvexo::platform::is_registered(dvexo::paths::exe_dir() / L"player.exe"))
            dvexo::platform::unregister_app();
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    dvexo::platform::set_app_user_model_id();
    auto args = parse_args();  // first: it may move the data folder
    dvexo::log::init(L"player");
    dvexo::platform::install_crash_handler({.prefix = L"player"});
    const bool standalone = !args.options.perf_report.empty() || !args.options.data_root.empty();

    // Single instance: later launches hand their files to the running window and exit.
    dvexo::platform::SingleInstance instance;
    if (!standalone && !instance.try_become_primary()) {
        if (dvexo::platform::forward_to_primary(args.raw, 2000)) return 0;
        // The primary is hung or still starting: open our own window rather than nothing.
    }
    dvexo::platform::hold_setup_mutex();  // lets the installer detect a running player

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int code = 1;
    {
        auto crash = dvexo::platform::take_crash_marker();
        dvexo::app::MainWindow window(std::move(args.options));
        if (window.create(show_cmd)) {
            if (crash) window.notify_previous_crash();
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            code = static_cast<int>(msg.wParam);
        }
    }
    CoUninitialize();
    return code;
}
