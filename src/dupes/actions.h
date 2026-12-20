#pragma once
// File actions for the duplicate finder. Safety rules (spec M3):
//  - only the exact paths passed in are touched; nothing is derived or expanded;
//  - "remove" means Recycle Bin (IFileOperation + FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO),
//    never a permanent delete;
//  - read-only / locked / vanished files fail individually, the rest proceed;
//  - every attempt is appended to an action log (UTF-8, one line per file).
#include <filesystem>
#include <string>
#include <vector>

namespace dvexo::dupes {

enum class ActionKind { Recycle, Move };

struct ActionResult {
    std::filesystem::path path;
    bool ok = false;
    std::string error;                 // empty on success
    std::filesystem::path destination; // Move: new location; Recycle: empty (restore from Recycle Bin)
};

// Default: paths::cache_dir()/logs/dupes_actions.log
std::filesystem::path default_action_log();

// Must be called on a thread where COM can be initialised (the function does it itself, STA).
std::vector<ActionResult> recycle_files(const std::vector<std::filesystem::path>& files,
                                        const std::filesystem::path& action_log = default_action_log());

// Moves into `dest_dir` (created if missing). Name clashes get " (2)", " (3)", ... appended.
std::vector<ActionResult> move_files(const std::vector<std::filesystem::path>& files,
                                     const std::filesystem::path& dest_dir,
                                     const std::filesystem::path& action_log = default_action_log());

} // namespace dvexo::dupes
