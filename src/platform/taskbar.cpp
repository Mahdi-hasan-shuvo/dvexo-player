#include "platform/taskbar.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <vector>

#include <shobjidl.h>
#include <wil/com.h>

namespace dvexo::platform {
namespace {

constexpr UINT kIdPrevious = 0xD701;
constexpr UINT kIdPlayPause = 0xD702;
constexpr UINT kIdNext = 0xD703;

struct Pt {
    float x, y;
};

bool in_triangle(Pt p, Pt a, Pt b, Pt c) {
    auto side = [](Pt p1, Pt p2, Pt p3) {
        return (p1.x - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (p1.y - p3.y);
    };
    const float d1 = side(p, a, b), d2 = side(p, b, c), d3 = side(p, c, a);
    const bool neg = d1 < 0 || d2 < 0 || d3 < 0;
    const bool pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(neg && pos);
}

bool in_rect(Pt p, float x0, float y0, float x1, float y1) {
    return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1;
}

// Shapes in a unit square, y down.
bool covered(Glyph g, Pt p) {
    switch (g) {
    case Glyph::Play:
        return in_triangle(p, {0.30f, 0.18f}, {0.30f, 0.82f}, {0.80f, 0.50f});
    case Glyph::Pause:
        return in_rect(p, 0.27f, 0.20f, 0.42f, 0.80f) || in_rect(p, 0.58f, 0.20f, 0.73f, 0.80f);
    case Glyph::Next:
        return in_triangle(p, {0.20f, 0.20f}, {0.20f, 0.80f}, {0.64f, 0.50f}) ||
               in_rect(p, 0.66f, 0.20f, 0.78f, 0.80f);
    case Glyph::Previous:
        return in_triangle(p, {0.80f, 0.20f}, {0.80f, 0.80f}, {0.36f, 0.50f}) ||
               in_rect(p, 0.22f, 0.20f, 0.34f, 0.80f);
    }
    return false;
}

} // namespace

HICON make_glyph_icon(Glyph glyph, int px, COLORREF color) {
    px = std::clamp(px, 8, 256);
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = px;
    bi.bV5Height = -px; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color_bmp =
        CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color_bmp || !bits) return nullptr;

    constexpr int kSS = 4; // 4x4 supersampling for smooth edges
    auto* out = static_cast<uint32_t*>(bits);
    const uint32_t rgb = (static_cast<uint32_t>(GetRValue(color)) << 16) |
                         (static_cast<uint32_t>(GetGValue(color)) << 8) | GetBValue(color);
    for (int y = 0; y < px; ++y) {
        for (int x = 0; x < px; ++x) {
            int hits = 0;
            for (int sy = 0; sy < kSS; ++sy)
                for (int sx = 0; sx < kSS; ++sx) {
                    const Pt p{(static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSS) /
                                   static_cast<float>(px),
                               (static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSS) /
                                   static_cast<float>(px)};
                    hits += covered(glyph, p) ? 1 : 0;
                }
            const uint32_t alpha = static_cast<uint32_t>(hits * 255 / (kSS * kSS));
            out[y * px + x] =
                (alpha << 24) | (alpha ? rgb : 0); // icons use straight (non-premultiplied) alpha
        }
    }

    HBITMAP mask = CreateBitmap(px, px, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = color_bmp;
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color_bmp);
    if (mask) DeleteObject(mask);
    return icon;
}

struct Taskbar::Impl {
    HWND hwnd = nullptr;
    wil::com_ptr_nothrow<ITaskbarList3> list;
    ThumbIcons icons;
    bool playing = false;
    bool can_previous = true;
    bool can_next = true;
    bool buttons_added = false;
    TaskbarProgress state = TaskbarProgress::None;
    double fraction = 0;
};

Taskbar::Taskbar(HWND hwnd) : impl_(std::make_unique<Impl>()) {
    impl_->hwnd = hwnd;
}
Taskbar::~Taskbar() = default;

UINT Taskbar::button_created_message() {
    static const UINT id = RegisterWindowMessageW(L"TaskbarButtonCreated");
    return id;
}

void Taskbar::allow_messages(HWND hwnd) {
    ChangeWindowMessageFilterEx(hwnd, button_created_message(), MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd, WM_COMMAND, MSGFLT_ALLOW, nullptr);
}

std::optional<ThumbButton> Taskbar::thumb_button_from_command(WPARAM wp) {
    if (HIWORD(wp) != THBN_CLICKED) return std::nullopt;
    switch (LOWORD(wp)) {
    case kIdPrevious:
        return ThumbButton::Previous;
    case kIdPlayPause:
        return ThumbButton::PlayPause;
    case kIdNext:
        return ThumbButton::Next;
    default:
        return std::nullopt;
    }
}

bool Taskbar::on_button_created() {
    impl_->list = wil::CoCreateInstanceNoThrow<ITaskbarList3>(CLSID_TaskbarList);
    if (!impl_->list || FAILED(impl_->list->HrInit())) {
        impl_->list.reset();
        return false;
    }
    impl_->buttons_added = false; // Explorer restarted or first time: the old buttons are gone
    apply_buttons();
    set_progress(impl_->state, impl_->fraction);
    return true;
}

void Taskbar::set_progress(TaskbarProgress state, double fraction) {
    impl_->state = state;
    impl_->fraction = std::clamp(fraction, 0.0, 1.0);
    if (!impl_->list) return;
    TBPFLAG flag = TBPF_NOPROGRESS;
    switch (state) {
    case TaskbarProgress::None:
        flag = TBPF_NOPROGRESS;
        break;
    case TaskbarProgress::Indeterminate:
        flag = TBPF_INDETERMINATE;
        break;
    case TaskbarProgress::Normal:
        flag = TBPF_NORMAL;
        break;
    case TaskbarProgress::Paused:
        flag = TBPF_PAUSED;
        break;
    case TaskbarProgress::Error:
        flag = TBPF_ERROR;
        break;
    }
    impl_->list->SetProgressState(impl_->hwnd, flag);
    if (state == TaskbarProgress::Normal || state == TaskbarProgress::Paused ||
        state == TaskbarProgress::Error)
        impl_->list->SetProgressValue(impl_->hwnd,
                                      static_cast<ULONGLONG>(std::lround(impl_->fraction * 10000.0)), 10000);
}

void Taskbar::set_icons(const ThumbIcons& icons) {
    impl_->icons = icons;
    apply_buttons();
}

void Taskbar::set_playing(bool playing) {
    if (impl_->playing == playing) return;
    impl_->playing = playing;
    apply_buttons();
}

void Taskbar::set_navigation(bool can_previous, bool can_next) {
    if (impl_->can_previous == can_previous && impl_->can_next == can_next) return;
    impl_->can_previous = can_previous;
    impl_->can_next = can_next;
    apply_buttons();
}

void Taskbar::apply_buttons() {
    if (!impl_->list || !impl_->icons.play) return;
    std::array<THUMBBUTTON, 3> b{};
    auto fill = [](THUMBBUTTON& t, UINT id, HICON icon, const wchar_t* tip, bool enabled) {
        t.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        t.iId = id;
        t.hIcon = icon;
        wcsncpy_s(t.szTip, tip, _TRUNCATE);
        t.dwFlags = enabled ? THBF_ENABLED : THBF_DISABLED;
    };
    fill(b[0], kIdPrevious, impl_->icons.previous, L"Previous", impl_->can_previous);
    fill(b[1], kIdPlayPause, impl_->playing ? impl_->icons.pause : impl_->icons.play,
         impl_->playing ? L"Pause" : L"Play", true);
    fill(b[2], kIdNext, impl_->icons.next, L"Next", impl_->can_next);
    // ThumbBarAddButtons can only be called once per button-created cycle; later changes go through
    // ThumbBarUpdateButtons.
    if (!impl_->buttons_added) {
        impl_->buttons_added = SUCCEEDED(impl_->list->ThumbBarAddButtons(impl_->hwnd, 3, b.data()));
    } else {
        impl_->list->ThumbBarUpdateButtons(impl_->hwnd, 3, b.data());
    }
}

} // namespace dvexo::platform
