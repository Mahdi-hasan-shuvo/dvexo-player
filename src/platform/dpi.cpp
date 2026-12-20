#include "platform/dpi.h"

namespace dvexo::platform {

void ensure_per_monitor_dpi() {
    if (GetAwarenessFromDpiAwarenessContext(GetThreadDpiAwarenessContext()) ==
        DPI_AWARENESS_PER_MONITOR_AWARE)
        return;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

UINT window_dpi(HWND hwnd) {
    if (!hwnd) return 96;
    const UINT dpi = GetDpiForWindow(hwnd);
    return dpi ? dpi : 96;
}

bool reduce_motion() {
    BOOL animations = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) return false;
    return !animations;
}

bool high_contrast() {
    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) return false;
    return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

} // namespace dvexo::platform
