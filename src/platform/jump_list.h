#pragma once
// Recent files on the taskbar/Start jump list.
//
// set_app_user_model_id() must run first thing in wWinMain, before any window is created. The
// installer's Start menu shortcut carries the same AppUserModelID (installer/dvexo.iss), otherwise
// pinned icons and jump lists split into two taskbar buttons.
//
// Windows only lists a recent file under our jump list when its extension is registered to us
// (OpenWithProgids, see associations.h).
#include <filesystem>

namespace dvexo::platform {

inline constexpr wchar_t kAppUserModelId[] = L"Dvexo.Player";

bool set_app_user_model_id();

// Adds a file to Windows' recent documents for our AppUserModelID (cheap; safe to call on open).
bool add_recent(const std::filesystem::path& file);

// Builds the jump list with the "Recent" known category. Do it off the startup path (e.g. after the
// first frame); it is a few ms of COM work.
bool rebuild_jump_list();

// Clears our recent items and jump list (privacy action in Settings).
bool clear_recent();

} // namespace dvexo::platform
