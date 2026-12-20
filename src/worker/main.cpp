// worker.exe: background jobs for DVEXO Player (duplicate scans, seek previews).
// Started on demand by dvexo_worker_client, exits when idle. No window.
//   worker.exe [--pipe <name>] [--idle-ms <ms>] [--data-root <dir>]
#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"
#include "worker/ipc_protocol.h"
#include "worker/server.h"

#include <algorithm>
#include <functional>
#include <string>

// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    using namespace dvexo;
    // Fail with an error code instead of a modal dialog (no one would see it).
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);

    worker::ServerOptions opts;
    opts.pipe_name = worker::default_pipe_name();
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i + 1 < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--pipe")
            opts.pipe_name = argv[++i];
        else if (a == L"--idle-ms")
            opts.idle_ms = std::max(100, _wtoi(argv[++i]));
        else if (a == L"--data-root")
            paths::set_root_override(argv[++i]); // tests: keep cache/logs in a temp dir
    }
    if (argv) LocalFree(argv);
    // Only pipes in the local namespace.
    if (!opts.pipe_name.starts_with(L"\\\\.\\pipe\\")) return 4;

    log::init(L"worker");
    // Single instance per pipe name.
    const std::wstring mutex_name =
        L"Local\\dvexo-worker-" + std::to_wstring(std::hash<std::wstring>{}(fold_case(opts.pipe_name)));
    HANDLE mutex = CreateMutexW(nullptr, TRUE, mutex_name.c_str());
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) CloseHandle(mutex);
        return 0; // another worker already serves this pipe
    }
    log::info("worker: start pid {}", GetCurrentProcessId());
    int code = 0;
    {
        worker::WorkerServer server(opts);
        code = server.run();
    }
    log::info("worker: exit {}", code);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return code;
}
