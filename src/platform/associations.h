#pragma once
// File-type registration for Windows "Open with" and Default Apps.
//
// What register_app() writes (paths relative to <root>\<prefix>; the real install uses
// HKCU or HKLM with an empty prefix, tests use a scratch prefix):
//   Software\Classes\DvexoPlayer.<Family>                 ProgID: name, FriendlyTypeName, DefaultIcon,
//                                                         shell\open\command = "<exe>" "%1"
//   Software\Classes\.<ext>\OpenWithProgids               value DvexoPlayer.<Family> (empty). The
//                                                         extension's default value is never touched.
//   Software\DvexoPlayer\Capabilities                     ApplicationName/Description/Icon,
//                                                         FileAssociations\.<ext> = ProgID
//   Software\RegisteredApplications                       "DVEXO Player" = Software\DvexoPlayer\Capabilities
// No Software\Classes\Applications\player.exe key: that key is shared by every program whose exe
// is called player.exe, so writing it could clobber another app.
// installer/dvexo.iss writes exactly the same keys; keep them in sync.
//
// Windows 10/11 do not let apps set themselves as default silently. open_default_apps_settings()
// opens the Settings page where the user confirms it.
#include "common/result.h"
#include "platform/file_types.h"

#include <filesystem>
#include <string>
#include <vector>

#include <windows.h>

namespace dvexo::platform {

inline constexpr wchar_t kRegisteredAppName[] = L"DVEXO Player";
inline constexpr wchar_t kCapabilitiesPath[] = L"Software\\DvexoPlayer\\Capabilities";

// ProgID for a family: L"DvexoPlayer.Video" / ".Audio" / ".Image".
std::wstring prog_id(MediaFamily family);

struct RegistryTarget {
    HKEY root = HKEY_CURRENT_USER; // HKEY_LOCAL_MACHINE for an all-users install (needs admin)
    std::wstring prefix;           // e.g. L"Software\\DvexoPlayerTest\\" in tests; empty for real
    bool notify_shell = true;      // SHChangeNotify(SHCNE_ASSOCCHANGED) afterwards

    static RegistryTarget current_user() { return {}; }
    static RegistryTarget local_machine() { return {HKEY_LOCAL_MACHINE, {}, true}; }
};

struct RegisterOptions {
    std::filesystem::path exe; // full path to player.exe
    std::vector<MediaFamily> families{kAllFamilies.begin(), kAllFamilies.end()};
};

// Writes the ProgIDs, OpenWithProgids entries, Capabilities and RegisteredApplications value for the
// selected families. Families not listed are unregistered so the result matches the selection.
Status register_app(const RegisterOptions& options, const RegistryTarget& target = {});

// Removes everything register_app() wrote, for every family. Leaves other apps' entries alone:
// only our values are deleted, then .<ext>\OpenWithProgids and .<ext> keys that became completely
// empty (no values, no subkeys).
Status unregister_app(const RegistryTarget& target = {});

// Read-only: are our entries in `target`, and do they open this exe? (Another copy may own them.)
bool is_registered(const std::filesystem::path& exe, const RegistryTarget& target = {});

// Opens Settings > Default apps on DVEXO's page (Windows 11 2023-04 or later; older builds show the
// general Default apps page). per_machine selects registeredAppMachine instead of registeredAppUser.
bool open_default_apps_settings(bool per_machine = false);

// Read-only: does Windows currently open .<ext> with one of our ProgIDs (or player.exe)?
bool is_default_for(std::wstring_view ext);

} // namespace dvexo::platform
