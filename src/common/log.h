#pragma once
// Tiny rotating logger. Thread-safe. Writes UTF-8 lines to <log_dir>/<name>.log,
// rotating to .1 at 1 MB. Logging is cheap when the file is not yet open (lazy).
#include <format>
#include <string>
#include <string_view>

namespace dvexo::log {

enum class Level { Debug, Info, Warn, Error };

void init(std::wstring_view name);  // e.g. L"player"; safe to call once per process
void write(Level level, std::string_view msg);

template <typename... A> void info(std::format_string<A...> f, A&&... a) {
    write(Level::Info, std::format(f, std::forward<A>(a)...));
}
template <typename... A> void warn(std::format_string<A...> f, A&&... a) {
    write(Level::Warn, std::format(f, std::forward<A>(a)...));
}
template <typename... A> void error(std::format_string<A...> f, A&&... a) {
    write(Level::Error, std::format(f, std::forward<A>(a)...));
}
template <typename... A> void debug(std::format_string<A...> f, A&&... a) {
#ifndef NDEBUG
    write(Level::Debug, std::format(f, std::forward<A>(a)...));
#endif
}

} // namespace dvexo::log
