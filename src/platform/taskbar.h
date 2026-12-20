#pragma once
// Taskbar button integration: progress bar and the thumbnail toolbar (prev / play-pause / next under
// the taskbar preview).
//
// Wiring in the window procedure:
//     if (msg == Taskbar::button_created_message()) { taskbar.on_button_created(); return 0; }
//     case WM_COMMAND:
//         if (auto b = Taskbar::thumb_button_from_command(wp)) { ...; return 0; }
// Call Taskbar::allow_messages(hwnd) once after creating the window (matters when elevated).
#include <memory>
#include <optional>

#include <windows.h>

namespace dvexo::platform {

enum class ThumbButton { Previous, PlayPause, Next };

enum class TaskbarProgress { None, Indeterminate, Normal, Paused, Error };

enum class Glyph { Previous, Play, Pause, Next };

struct ThumbIcons {
    HICON previous = nullptr;
    HICON play = nullptr;
    HICON pause = nullptr;
    HICON next = nullptr;
};

class Taskbar {
public:
    explicit Taskbar(HWND hwnd);
    ~Taskbar();
    Taskbar(const Taskbar&) = delete;
    Taskbar& operator=(const Taskbar&) = delete;

    static UINT button_created_message();
    // Lets "TaskbarButtonCreated" and thumb-button WM_COMMAND through UIPI if we run elevated.
    static void allow_messages(HWND hwnd);
    static std::optional<ThumbButton> thumb_button_from_command(WPARAM wp);

    // Call on TaskbarButtonCreated (also sent again after Explorer restarts). Re-adds the buttons.
    bool on_button_created();

    void set_progress(TaskbarProgress state, double fraction = 0.0);

    // Icons are borrowed, not owned; keep them alive while the window exists. Tooltips are fixed
    // English placeholders until the localization layer exists (TODO(l10n)).
    void set_icons(const ThumbIcons& icons);
    void set_playing(bool playing);
    void set_navigation(bool can_previous, bool can_next);

private:
    void apply_buttons();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Draws a simple anti-aliased media glyph (triangle / bars) as a 32-bit alpha HICON of size px
// (16 at 96 DPI; use GetSystemMetricsForDpi(SM_CXSMICON, dpi)). Caller owns it: DestroyIcon().
HICON make_glyph_icon(Glyph glyph, int px, COLORREF color = RGB(0xF2, 0xF0, 0xEB));

} // namespace dvexo::platform
