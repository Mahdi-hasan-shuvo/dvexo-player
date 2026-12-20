#pragma once
// Minidumps on crash, kept locally (never uploaded).
//
// wWinMain, right after paths/log setup:
//     platform::install_crash_handler();                 // dumps go to cache_dir()/crashes
//     if (auto dump = platform::take_crash_marker()) show_note("DVEXO closed unexpectedly", *dump);
//
// The handler writes the dump from a pre-started helper thread (the crashing thread may have no
// stack left), keeps the newest `keep` dumps, and drops a marker file so the next launch can show a
// friendly note. It also catches pure-virtual calls, CRT invalid-parameter errors and
// std::terminate.
#include <filesystem>
#include <optional>

#include <windows.h>

namespace dvexo::platform {

struct CrashHandlerOptions {
    std::filesystem::path dir;       // empty = paths::cache_dir() / "crashes"
    std::wstring prefix = L"player"; // dump file name prefix, e.g. "worker" for worker.exe
    int keep = 5;
};

void install_crash_handler(const CrashHandlerOptions& options = {});

// Writes a minidump of this process into dir and prunes to `keep` dumps. ep may be nullptr (dump
// without exception record). Returns the dump path. Used by the handler and by tests; avoid
// calling it on a thread that is short of stack.
std::optional<std::filesystem::path> write_minidump(EXCEPTION_POINTERS* ep, DWORD thread_id,
                                                    const std::filesystem::path& dir,
                                                    std::wstring_view prefix = L"player", int keep = 5);

// If the previous run crashed, returns its dump path and removes the marker (one-shot).
std::optional<std::filesystem::path> take_crash_marker(const std::filesystem::path& dir = {});

// The marker file name inside the crash folder.
inline constexpr wchar_t kCrashMarkerName[] = L"last_crash.txt";

} // namespace dvexo::platform
