#include "common/log.h"

#include "common/paths.h"
#include "common/strings.h"

#include <cstdio>
#include <mutex>

#include <windows.h>

namespace dvexo::log {
namespace {

constexpr long kMaxBytes = 1 << 20;

std::mutex g_mu;
std::wstring g_name = L"dvexo";
FILE* g_file = nullptr;

void open_locked() {
    auto dir = paths::log_dir();
    auto path = dir / (g_name + L".log");
    g_file = _wfsopen(path.c_str(), L"ab", _SH_DENYNO);
    if (g_file && ftell(g_file) == 0) fseek(g_file, 0, SEEK_END);
    if (g_file && ftell(g_file) > kMaxBytes) {
        fclose(g_file);
        auto old = dir / (g_name + L".1.log");
        MoveFileExW(path.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
        g_file = _wfsopen(path.c_str(), L"ab", _SH_DENYNO);
    }
}

const char* tag(Level l) {
    switch (l) {
    case Level::Debug: return "D";
    case Level::Info: return "I";
    case Level::Warn: return "W";
    case Level::Error: return "E";
    }
    return "?";
}

} // namespace

void init(std::wstring_view name) {
    std::lock_guard lock(g_mu);
    g_name = name;
}

void write(Level level, std::string_view msg) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard lock(g_mu);
    if (!g_file) open_locked();
    if (!g_file) return;
    std::fprintf(g_file, "%04u-%02u-%02u %02u:%02u:%02u.%03u %s [%lu] %.*s\n", t.wYear, t.wMonth, t.wDay,
                 t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, tag(level), GetCurrentThreadId(),
                 static_cast<int>(msg.size()), msg.data());
    std::fflush(g_file);
}

} // namespace dvexo::log
