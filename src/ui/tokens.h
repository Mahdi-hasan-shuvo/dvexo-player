#pragma once
// Design tokens. Mirrors docs/DESIGN_SYSTEM.md exactly; change both together.
// UI code must not use literal colors, sizes or durations: use these.
#include <cstdint>

namespace dvexo::ui::tokens {

struct Rgba {
    float r, g, b, a;
};
constexpr Rgba hex(uint32_t rgb, float a = 1.0f) {
    return {((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a};
}

namespace color {
inline constexpr Rgba video_bg = hex(0x000000);
inline constexpr Rgba bg = hex(0x0F0E0D);
inline constexpr Rgba surface = hex(0x1A1817);
inline constexpr Rgba surface_raised = hex(0x24211F);
inline constexpr Rgba overlay_scrim = hex(0x0F0E0D, 0.72f);
inline constexpr Rgba line = hex(0xFFFFFF, 0.10f);
inline constexpr Rgba line_strong = hex(0xFFFFFF, 0.18f);
inline constexpr Rgba text = hex(0xEDE9E3);
inline constexpr Rgba text_muted = hex(0xA39E97);
inline constexpr Rgba text_faint = hex(0x6E6963);
inline constexpr Rgba accent = hex(0xC8B38A);
inline constexpr Rgba accent_hover = hex(0xD8C6A0);
inline constexpr Rgba accent_on = hex(0x14120F);
inline constexpr Rgba danger = hex(0xD98068);
inline constexpr Rgba danger_soft = hex(0xD98068, 0.14f);  // destructive button fill
inline constexpr Rgba accent_soft = hex(0xC8B38A, 0.14f);  // selected / recommended tint
inline constexpr Rgba dialog_scrim = hex(0x000000, 0.55f);
inline constexpr Rgba danger_hover = hex(0xE39580);              // solid destructive button hover
inline constexpr Rgba danger_soft_hover = hex(0xD98068, 0.22f);  // destructive button hover fill
inline constexpr Rgba danger_line = hex(0xD98068, 0.45f);        // error card border
inline constexpr Rgba accent_line = hex(0xC8B38A, 0.55f);        // OCR line boxes
inline constexpr Rgba hover_tint = hex(0xFFFFFF, 0.05f);         // hover on transparent controls
inline constexpr Rgba image_scrim = hex(0x000000, 0.35f);        // thumbnail hover (play affordance)
inline constexpr Rgba removed_veil = hex(0x0F0E0D, 0.60f);       // dims a card whose file was removed
inline constexpr Rgba shadow = hex(0x000000, 0.10f);             // one layer of the stacked popover shadow
inline constexpr Rgba seek_buffered = hex(0xFFFFFF, 0.26f);
inline constexpr Rgba scrim_bottom_end = hex(0x000000, 0.60f);  // bottom legibility gradient
inline constexpr uint32_t bg_colorref = 0x000D0E0F;               // COLORREF (BGR) of `bg`
}  // namespace color

namespace type {
struct Style {
    float size;
    int weight;
    float tracking;  // DIPs added between characters
    bool tabular;
};
inline constexpr Style caption{12.0f, 450, 0.2f, false};
inline constexpr Style body{14.0f, 400, 0.0f, false};
inline constexpr Style body_strong{14.0f, 550, 0.0f, false};
inline constexpr Style title{16.0f, 550, -0.1f, false};
inline constexpr Style time{13.0f, 500, 0.3f, true};
inline constexpr Style display{28.0f, 300, -0.4f, true};
inline constexpr Style headline{22.0f, 600, -0.2f, false};  // section page titles
inline constexpr Style label{13.0f, 500, 0.1f, false};      // buttons, tabs, badges
inline constexpr Style meta{12.0f, 450, 0.1f, true};        // resolution / bitrate / size rows (tabular)
inline constexpr float line_height = 1.45f;
inline constexpr const wchar_t* family = L"Inter";
inline constexpr const wchar_t* bengali_family = L"Noto Sans Bengali";
}  // namespace type

namespace space {
inline constexpr float s1 = 4, s2 = 8, s3 = 12, s4 = 16, s5 = 24, s6 = 32, s7 = 48;
}

namespace radius {
inline constexpr float sm = 4, md = 8, lg = 12, pill = 999;
}

namespace size {
inline constexpr float control_bar_h = 64;      // button row
inline constexpr float bottom_layer_h = 160;    // scrim gradient height incl. seek bar
inline constexpr float top_layer_h = 56;
inline constexpr float icon = 20;
inline constexpr float icon_stroke = 1.5f;
inline constexpr float hit = 32;
inline constexpr float button_gap = 12;
inline constexpr float side_pad = 16;
inline constexpr float seek_track = 3;
inline constexpr float seek_track_hover = 6;
inline constexpr float seek_thumb = 12;
inline constexpr float seek_hit = 20;           // vertical hit band of the seek bar
inline constexpr float volume_slider_w = 80;
inline constexpr float focus_ring = 1.5f;
inline constexpr float focus_offset = 2;
inline constexpr float popover_w = 240;
inline constexpr float row_h = 36;
inline constexpr float preview_w = 192;         // seek preview thumbnail width
inline constexpr float app_icon = 24;           // beside the wordmark
inline constexpr float app_icon_large = 88;     // empty player
inline constexpr float nav_h = 56;              // section navigation strip
inline constexpr float nav_pill_h = 32;
inline constexpr float page_max_w = 1760;       // Text capture and Audio; Duplicates uses the full width
inline constexpr float page_pad = 24;
inline constexpr float card_min_w = 300;        // duplicate cards: columns = width / this
inline constexpr float card_max_w = 480;
inline constexpr float checkbox = 22;
// Page zoom, on top of the Windows DPI scale: 1 up to zoom_from, rising to zoom_max at zoom_to.
inline constexpr float zoom_from = 1280, zoom_to = 3840, zoom_max = 1.5f;
inline constexpr float zoom_min_h = 720;        // a zoomed page always shows at least this height
inline constexpr float button_h = 32;
inline constexpr float dialog_w = 440;
inline constexpr float settings_max_w = 720;    // settings column
}  // namespace size

namespace shadow {
inline constexpr float popover_alpha = 0.40f, popover_blur = 24, popover_y = 8;
}

namespace motion {
inline constexpr int fast_ms = 120;
inline constexpr int base_ms = 160;
inline constexpr int slow_ms = 200;
inline constexpr int osd_hold_ms = 900;
inline constexpr int idle_hide_ms = 2000;
// ease-out: cubic-bezier(0.2, 0, 0, 1)
inline constexpr float ease_x1 = 0.2f, ease_y1 = 0.0f, ease_x2 = 0.0f, ease_y2 = 1.0f;
}  // namespace motion

}  // namespace dvexo::ui::tokens
