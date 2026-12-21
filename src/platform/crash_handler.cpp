#include "platform/crash_handler.h"

#include "common/paths.h"
#include "common/strings.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <dbghelp.h>
#include <exception>
#include <format>
#include <fstream>
#include <vector>

namespace dvexo::platform {
namespace {

using MiniDumpWriteDumpFn = decltype(&MiniDumpWriteDump);

constexpr DWORD kCodePureCall = 0xE0D5C001;
constexpr DWORD kCodeInvalidParameter = 0xE0D5C002;
constexpr DWORD kCodeTerminate = 0xE0D5C003;
constexpr DWORD kCodeAbort = 0xE0D5C004;

std::atomic<MiniDumpWriteDumpFn> g_write_dump{nullptr};

MiniDumpWriteDumpFn load_dbghelp() {
    if (auto fn = g_write_dump.load()) return fn;
    // System32 copy only; never a dbghelp.dll planted next to a media file or in the CWD.
    HMODULE m = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return nullptr;
    auto fn = reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(m, "MiniDumpWriteDump"));
    g_write_dump.store(fn);
    return fn;
}

std::filesystem::path default_dir() {
    return paths::cache_dir() / L"crashes";
}

void prune(const std::filesystem::path& dir, std::wstring_view prefix, int keep) {
    std::error_code ec;
    std::vector<std::filesystem::directory_entry> dumps;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        const std::wstring name = e.path().filename().wstring();
        if (e.is_regular_file(ec) && name.starts_with(prefix) && name.ends_with(L".dmp")) dumps.push_back(e);
    }
    if (static_cast<int>(dumps.size()) <= keep) return;
    // Names embed a sortable timestamp, so lexical order is chronological.
    std::sort(dumps.begin(), dumps.end(), [](const auto& a, const auto& b) { return a.path() < b.path(); });
    for (size_t i = 0; i + static_cast<size_t>(std::max(keep, 0)) < dumps.size(); ++i)
        std::filesystem::remove(dumps[i].path(), ec);
}

struct HandlerState {
    CrashHandlerOptions options;
    HANDLE request = nullptr;
    HANDLE done = nullptr;
    EXCEPTION_POINTERS* ep = nullptr;
    DWORD thread_id = 0;
    std::atomic<bool> busy{false};
};
HandlerState* g_state = nullptr; // created once, intentionally never freed

DWORD WINAPI helper_thread(void*) {
    load_dbghelp(); // off the startup path, and not inside the crash
    WaitForSingleObject(g_state->request, INFINITE);
    write_minidump(g_state->ep, g_state->thread_id, g_state->options.dir, g_state->options.prefix,
                   g_state->options.keep);
    SetEvent(g_state->done);
    return 0;
}

LONG WINAPI unhandled_filter(EXCEPTION_POINTERS* ep) {
    if (!g_state || g_state->busy.exchange(true)) return EXCEPTION_CONTINUE_SEARCH; // crash while dumping
    g_state->ep = ep;
    g_state->thread_id = GetCurrentThreadId();
    SetEvent(g_state->request);
    WaitForSingleObject(g_state->done, 60'000);
    return EXCEPTION_EXECUTE_HANDLER; // terminate without the WER dialog
}

[[noreturn]] void raise_fatal(DWORD code) {
    RaiseException(code, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    TerminateProcess(GetCurrentProcess(), code);
    for (;;)
        Sleep(INFINITE); // not reached; keeps [[noreturn]] honest
}

void on_purecall() {
    raise_fatal(kCodePureCall);
}
void on_invalid_parameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) {
    raise_fatal(kCodeInvalidParameter);
}
void on_terminate() {
    raise_fatal(kCodeTerminate);
}
void on_abort(int) {
    raise_fatal(kCodeAbort);
}

} // namespace

std::optional<std::filesystem::path> write_minidump(EXCEPTION_POINTERS* ep, DWORD thread_id,
                                                    const std::filesystem::path& dir_in,
                                                    std::wstring_view prefix, int keep) {
    const auto write = load_dbghelp();
    if (!write) return std::nullopt;
    const std::filesystem::path dir = dir_in.empty() ? default_dir() : dir_in;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    SYSTEMTIME t{};
    GetLocalTime(&t);
    const std::wstring name =
        std::format(L"{}-{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}-{}.dmp", prefix, t.wYear, t.wMonth, t.wDay,
                    t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId());
    const std::filesystem::path path = dir / name;
    HANDLE file = CreateFileW(paths::long_path(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;

    MINIDUMP_EXCEPTION_INFORMATION mei{};
    mei.ThreadId = thread_id;
    mei.ExceptionPointers = ep;
    mei.ClientPointers = FALSE;
    const auto type =
        static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
    // Dumping our own process can fail now and then, because other threads may change memory while it is
    // read. Try again, and settle for the simplest dump on the last attempt.
    BOOL ok = FALSE;
    DWORD error = 0;
    for (int attempt = 0; attempt < 4 && !ok; ++attempt) {
        if (attempt > 0) {
            Sleep(20);
            SetFilePointer(file, 0, nullptr, FILE_BEGIN);
            SetEndOfFile(file);
        }
        ok = write(GetCurrentProcess(), GetCurrentProcessId(), file, attempt < 3 ? type : MiniDumpNormal,
                   ep ? &mei : nullptr, nullptr, nullptr);
        if (!ok) error = GetLastError();
    }
    CloseHandle(file);
    if (!ok) {
        std::filesystem::remove(path, ec);
        SetLastError(error);
        return std::nullopt;
    }

    {
        std::ofstream marker(dir / kCrashMarkerName, std::ios::binary | std::ios::trunc);
        marker << narrow(path.wstring());
    }
    prune(dir, prefix, keep);
    return path;
}

std::optional<std::filesystem::path> take_crash_marker(const std::filesystem::path& dir_in) {
    const std::filesystem::path dir = dir_in.empty() ? default_dir() : dir_in;
    const std::filesystem::path marker = dir / kCrashMarkerName;
    std::error_code ec;
    if (!std::filesystem::exists(marker, ec)) return std::nullopt;
    std::string utf8;
    {
        std::ifstream in(marker, std::ios::binary);
        utf8.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::filesystem::remove(marker, ec);
    if (utf8.empty()) return std::nullopt;
    return std::filesystem::path(widen(utf8));
}

void install_crash_handler(const CrashHandlerOptions& options) {
    if (g_state) return;
    auto* state = new HandlerState();
    state->options = options;
    if (state->options.dir.empty()) state->options.dir = default_dir();
    state->request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    state->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_state = state;
    HANDLE thread = CreateThread(nullptr, 256 * 1024, helper_thread, nullptr, 0, nullptr);
    if (thread) {
        SetThreadDescription(thread, L"dvexo-crash-handler");
        CloseHandle(thread);
    }

    ULONG guarantee = 64 * 1024; // room for the filter to run after a stack overflow
    SetThreadStackGuarantee(&guarantee);
    SetUnhandledExceptionFilter(unhandled_filter);
    _set_purecall_handler(on_purecall);
    _set_invalid_parameter_handler(on_invalid_parameter);
    std::set_terminate(on_terminate);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::signal(SIGABRT, on_abort);
}

} // namespace dvexo::platform
