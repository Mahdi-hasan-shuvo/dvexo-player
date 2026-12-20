#pragma once
// DPI and accessibility settings.
//
// DPI awareness comes from src/platform/app.manifest (PerMonitorV2); add it to player.exe's sources
// (${DVEXO_APP_MANIFEST}). ensure_per_monitor_dpi() is a fallback for binaries without it.
// Re-query reduce_motion()/high_contrast() on WM_SETTINGCHANGE.
#include <windows.h>

namespace dvexo::platform {

// Sets PER_MONITOR_AWARE_V2 if the manifest did not. Harmless when already set.
void ensure_per_monitor_dpi();

UINT window_dpi(HWND hwnd); // 96 when hwnd is null
inline float dpi_scale(UINT dpi) {
    return static_cast<float>(dpi) / 96.0f;
}
inline int scale_px(int px96, UINT dpi) {
    return MulDiv(px96, static_cast<int>(dpi), 96);
}

// True when the user turned off "Animation effects" (Settings > Accessibility > Visual effects).
bool reduce_motion();

// True when a Windows contrast theme (high contrast) is active.
bool high_contrast();

} // namespace dvexo::platform
