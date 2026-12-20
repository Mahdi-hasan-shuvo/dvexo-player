#pragma once
#include <filesystem>

namespace dvexo::paths {

// Folder containing the running executable (or the DLL for in-proc modules).
std::filesystem::path exe_dir();

// True when "portable.flag" sits next to the exe.
bool is_portable();

// Settings JSON lives here: %APPDATA%\DvexoPlayer or <exe>\data in portable mode.
std::filesystem::path settings_dir();

// Cache, DB, logs: %LOCALAPPDATA%\DvexoPlayer or <exe>\data in portable mode.
std::filesystem::path cache_dir();

std::filesystem::path log_dir();

// Prefix with \\?\ (or \\?\UNC\) when longer than MAX_PATH so Win32 calls accept it.
std::wstring long_path(const std::filesystem::path& p);

// Testing hook: override the root of settings_dir()/cache_dir(). Empty = default behaviour.
void set_root_override(const std::filesystem::path& root);

} // namespace dvexo::paths
