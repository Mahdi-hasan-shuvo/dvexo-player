#include "ui/sections.h"

#include "ui/overlay.h"  // format_speed / format_time

#include <algorithm>
#include <cmath>
#include <format>

namespace dvexo::ui {
namespace t = tokens;

namespace {

constexpr int kZPage = 35, kZNav = 38;  // between the player chrome (10..30) and the OSD (40)

enum ButtonKind { kPrimary = 0, kSecondary = 1, kDestructive = 2, kGhost = 3, kDangerSolid = 4 };

struct NavItem {
    Section section;
    const wchar_t* label;
    Icon icon;
};
constexpr NavItem kNav[] = {
    {Section::Player, L"Player", Icon::Play},
    {Section::Duplicates, L"Duplicates", Icon::Duplicate},
    {Section::Ocr, L"Text capture", Icon::TextScan},
    {Section::Audio, L"Audio & Mini", Icon::AudioTrack},
};

constexpr float kDupBarH = 48;  // selection toolbar
constexpr float kNavIcon = 16, kNavItemPad = 12, kNavGap = 6;

void fill_round(Graphics& g, ID2D1DeviceContext* dc, const RectF& r, float radius, const t::Rgba& c) {
    radius = std::min(radius, std::min(r.w, r.h) / 2);  // pill = half the height, not an ellipse
    dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), g.brush(c));
}
void stroke_round(Graphics& g, ID2D1DeviceContext* dc, const RectF& r, float radius, const t::Rgba& c,
                  float width = 1.0f) {
    const D2D1_RECT_F d{r.x + width / 2, r.y + width / 2, r.right() - width / 2, r.bottom() - width / 2};
    dc->DrawRoundedRectangle(D2D1::RoundedRect(d, radius, radius), g.brush(c), width);
}

void zoom_context(ID2D1DeviceContext* dc, float zoom) {
    D2D1_MATRIX_3X2_F m;
    dc->GetTransform(&m);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * *D2D1::Matrix3x2F::ReinterpretBaseType(&m));
}

}  // namespace

SectionsView::SectionsView(Graphics& g) : g_(g) {
    nav_ = std::make_unique<Layer>(g, kZNav);
}

SectionsView::~SectionsView() = default;

void SectionsView::resize(float w, float h) {
    if (w == win_w_ && h == win_h_) return;
    win_w_ = w;
    win_h_ = h;
    apply_zoom();
    if (page_) page_->set_bounds({0, 0, w, h});
    draw_nav();
    if (on_page()) draw_page();
    g_.commit();
}

// Text, thumbnails, buttons and spacing all grow together with the window (like clamp() in CSS).
void SectionsView::apply_zoom() {
    zoom_ = 1;
    if (on_page()) {
        const float grow = (win_w_ - t::size::zoom_from) / (t::size::zoom_to - t::size::zoom_from);
        zoom_ = 1 + (t::size::zoom_max - 1) * std::clamp(grow, 0.0f, 1.0f);
        zoom_ = std::max(1.0f, std::min(zoom_, win_h_ / t::size::zoom_min_h));
    }
    w_ = win_w_ / zoom_;
    h_ = win_h_ / zoom_;
    nav_->set_bounds({0, 0, win_w_, t::size::nav_h * zoom_});
}

// ----- section switching -----------------------------------------------------------------------

void SectionsView::set_section(Section s) {
    if (s == section_) return;
    section_ = s;
    hover_id_ = press_id_ = drag_id_ = sid::None;
    region_drag_ = false;
    apply_zoom();
    if (on_page()) {
        if (!page_) {
            page_ = std::make_unique<Layer>(g_, kZPage);
            page_->set_bounds({0, 0, win_w_, win_h_});
        }
        page_->set_bounds({0, 0, win_w_, win_h_});
        page_->set_visible(true);
        page_->fade_to(1.0f, 0);
        draw_page();
        nav_->set_visible(true);
        nav_->fade_to(1.0f, 0);
    } else {
        if (page_) page_->set_visible(false);
        nav_->fade_to(nav_shown_player_ && nav_enabled_ ? 1.0f : 0.0f, 0);
    }
    draw_nav();
    g_.commit();
}

void SectionsView::show_nav_in_player(bool show) {
    nav_shown_player_ = show;
    if (on_page()) return;
    const int ms = reduce_motion_ ? 0 : (show ? t::motion::base_ms : t::motion::slow_ms);
    nav_->fade_to(show && nav_enabled_ ? 1.0f : 0.0f, ms);
    g_.commit();
}

void SectionsView::set_nav_enabled(bool on) {
    if (on == nav_enabled_) return;
    nav_enabled_ = on;
    nav_->set_visible(on || on_page());  // pages keep their navigation in fullscreen
    if (on) nav_->fade_to(on_page() || nav_shown_player_ ? 1.0f : 0.0f, 0);
    g_.commit();
}

void SectionsView::set_dupes(DupesVm vm) {
    dupes_ = std::move(vm);
    if (section_ == Section::Duplicates) {
        draw_page();
        g_.commit();
    }
}

void SectionsView::set_ocr(const OcrVm& vm) {
    ocr_ = vm;
    if (section_ == Section::Ocr) {
        draw_page();
        g_.commit();
    }
}

void SectionsView::set_audio(const AudioVm& vm) {
    audio_ = vm;
    if (section_ == Section::Audio) {
        draw_page();
        g_.commit();
    }
}

void SectionsView::set_image(int64_t key, const uint8_t* bgra, int w, int h, int stride) {
    if (!bgra || w <= 0 || h <= 0) return;
    wil::com_ptr<ID2D1Bitmap1> bmp;
    const D2D1_BITMAP_PROPERTIES1 p = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(g_.dc()->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(h)}, bgra, stride, p, bmp.put())))
        return;
    images_[key] = {std::move(bmp), draw_serial_};
    if (on_page()) {
        draw_page();
        g_.commit();
    }
}

void SectionsView::clear_images(int64_t from_key, int64_t to_key) {
    for (auto it = images_.lower_bound(from_key); it != images_.end() && it->first < to_key;) it = images_.erase(it);
}

void SectionsView::trim_images(int64_t from_key, size_t keep) {
    std::vector<std::pair<uint64_t, int64_t>> old;  // last drawn, key
    size_t n = 0;
    for (auto it = images_.lower_bound(from_key); it != images_.end(); ++it, ++n)
        if (it->second.drawn < draw_serial_) old.emplace_back(it->second.drawn, it->first);
    std::ranges::sort(old);
    for (size_t i = 0; i < old.size() && n > keep; ++i, --n) images_.erase(old[i].second);
}

// ----- drawing helpers ---------------------------------------------------------------------------

float SectionsView::text(ID2D1DeviceContext* dc, std::wstring_view s, const t::type::Style& st, float x, float y,
                         float max_w, const t::Rgba& c, int max_lines, DWRITE_TEXT_ALIGNMENT align) {
    if (max_w <= 0) return 0;
    const float line = st.size * t::type::line_height;
    auto l = g_.layout(s, st, max_w, line * static_cast<float>(max_lines) + 1.0f, align);
    if (!l) return 0;
    // Lines exactly as high as the space reserved for them, or the last one would not be shown.
    if (max_lines > 1) l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, line * 0.8f);
    l->SetWordWrapping(max_lines == 1 ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    wil::com_ptr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(g_.dwrite()->CreateEllipsisTrimmingSign(l.get(), ellipsis.put()))) {
        const DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        l->SetTrimming(&tr, ellipsis.get());
    }
    dc->DrawTextLayout({x, y}, l.get(), g_.brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    DWRITE_TEXT_METRICS m{};
    l->GetMetrics(&m);
    return std::min(m.height, line * static_cast<float>(max_lines));
}

float SectionsView::text_w(std::wstring_view s, const t::type::Style& st) const {
    auto l = g_.layout(s, st, 10000.0f);
    DWRITE_TEXT_METRICS m{};
    if (l) l->GetMetrics(&m);
    return std::ceil(m.widthIncludingTrailingWhitespace);
}

float SectionsView::button_width(std::wstring_view label, bool has_icon) const {
    return text_w(label, t::type::label) + 2 * t::space::s3 + (has_icon ? kNavIcon + kNavGap : 0.0f);
}

float SectionsView::button(ID2D1DeviceContext* dc, float x, float y, std::wstring_view label, int id, int64_t tag,
                           int kind, bool enabled, std::optional<Icon> icon, float min_w) {
    const float bw = std::max(min_w, button_width(label, icon.has_value()));
    const RectF r{x, y, bw, t::size::button_h};
    const bool hover = enabled && hover_id_ == id && hover_tag_ == tag && !hover_nav_;
    t::Rgba fill{0, 0, 0, 0}, fg = t::color::text, border{0, 0, 0, 0};
    switch (kind) {
    case kPrimary:
        fill = hover ? t::color::accent_hover : t::color::accent;
        fg = t::color::accent_on;
        break;
    case kSecondary:
        fill = hover ? t::color::surface_raised : t::color::surface;
        border = hover ? t::color::line_strong : t::color::line;
        break;
    case kDestructive:
        fill = hover ? t::color::danger_soft_hover : t::color::danger_soft;
        fg = t::color::danger;
        break;
    case kGhost:
        fill = hover ? t::color::surface_raised : t::Rgba{0, 0, 0, 0};
        fg = hover ? t::color::text : t::color::text_muted;
        break;
    case kDangerSolid:
        fill = hover ? t::color::danger_hover : t::color::danger;
        fg = t::color::accent_on;
        break;
    }
    if (!enabled) {
        fill.a *= 0.45f;
        fg = t::color::text_faint;
        if (kind == kPrimary) fill = t::color::surface_raised;
    }
    if (fill.a > 0) fill_round(g_, dc, r, t::radius::sm, fill);
    if (border.a > 0) stroke_round(g_, dc, r, t::radius::sm, border);
    float cx = x + (bw - button_width(label, icon.has_value())) / 2 + t::space::s3;
    if (icon) {
        draw_icon(g_, dc, *icon, cx, y + (t::size::button_h - kNavIcon) / 2, kNavIcon, fg);
        cx += kNavIcon + kNavGap;
    }
    text(dc, label, t::type::label, cx, y + (t::size::button_h - t::type::label.size * t::type::line_height) / 2,
         bw, fg);
    if (r.bottom() > t::size::nav_h && r.y < h_) hits_.push_back({r, id, tag, enabled});
    return bw;
}

void SectionsView::icon_button(ID2D1DeviceContext* dc, const RectF& r, Icon icon, int id, int64_t tag, bool active,
                               bool enabled) {
    const bool hover = enabled && hover_id_ == id && hover_tag_ == tag && !hover_nav_;
    if (hover) fill_round(g_, dc, r, t::radius::sm, t::color::surface_raised);
    const t::Rgba c = !enabled ? t::color::text_faint : active ? t::color::accent : hover ? t::color::text
                                                                                          : t::color::text_muted;
    draw_icon(g_, dc, icon, r.x + (r.w - t::size::icon) / 2, r.y + (r.h - t::size::icon) / 2, t::size::icon, c);
    if (r.bottom() > t::size::nav_h && r.y < h_) hits_.push_back({r, id, tag, enabled});
}

void SectionsView::slider(ID2D1DeviceContext* dc, const RectF& r, double fraction, int id) {
    if (drag_id_ == id) fraction = drag_value_;  // follow the pointer while dragging
    const float f = static_cast<float>(std::clamp(fraction, 0.0, 1.0));
    const bool active = hover_id_ == id || drag_id_ == id;
    const float th = active ? 5.0f : 4.0f;
    const RectF track{r.x, r.y + (r.h - th) / 2, r.w, th};
    fill_round(g_, dc, track, th / 2, t::color::line_strong);
    fill_round(g_, dc, {track.x, track.y, track.w * f, th}, th / 2, t::color::accent);
    if (active) {
        const float k = t::size::seek_thumb;
        dc->FillEllipse(D2D1::Ellipse({track.x + track.w * f, r.y + r.h / 2}, k / 2, k / 2),
                        g_.brush(t::color::text));
    }
    if (r.bottom() > t::size::nav_h && r.y < h_) hits_.push_back({r, id, 0, true});
}

void SectionsView::image_cover(ID2D1DeviceContext* dc, int64_t key, const RectF& r, bool fit) {
    auto it = images_.find(key);
    if (it == images_.end() || !it->second.bitmap) return;
    it->second.drawn = draw_serial_;
    const D2D1_SIZE_F sz = it->second.bitmap->GetSize();  // DIPs at 96 dpi == pixels
    if (sz.width <= 0 || sz.height <= 0) return;
    if (fit) {
        const float s = std::min(r.w / sz.width, r.h / sz.height);
        const float dw = sz.width * s, dh = sz.height * s;
        const D2D1_RECT_F d{r.x + (r.w - dw) / 2, r.y + (r.h - dh) / 2, r.x + (r.w + dw) / 2, r.y + (r.h + dh) / 2};
        dc->DrawBitmap(it->second.bitmap.get(), d, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, nullptr);
        return;
    }
    // Cover: crop the source to the destination's aspect ratio.
    const float da = r.w / r.h, sa = sz.width / sz.height;
    D2D1_RECT_F src{0, 0, sz.width, sz.height};
    if (sa > da) {
        const float cw = sz.height * da;
        src.left = (sz.width - cw) / 2;
        src.right = src.left + cw;
    } else {
        const float ch = sz.width / da;
        src.top = (sz.height - ch) / 2;
        src.bottom = src.top + ch;
    }
    dc->DrawBitmap(it->second.bitmap.get(), r.d2d(), 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &src);
}

RectF SectionsView::content_rect(float max_w) const {
    const float cw = std::max(200.0f, std::min(max_w, w_ - 2 * t::size::page_pad));
    return {(w_ - cw) / 2, t::size::nav_h, cw, std::max(0.0f, h_ - t::size::nav_h)};
}

// ----- navigation --------------------------------------------------------------------------------

void SectionsView::draw_nav() {
    if (w_ <= 0) return;
    nav_hits_.clear();
    const bool page = on_page();
    float item_w[kNavCount];
    float pill_w = t::space::s1;
    for (int i = 0; i < kNavCount; ++i) {
        item_w[i] = text_w(kNav[i].label, t::type::label) + 2 * kNavItemPad + kNavIcon + kNavGap;
        pill_w += item_w[i] + t::space::s1;
    }
    const bool compact = pill_w > w_ - 2 * t::space::s4;  // very narrow: icons only
    if (compact) {
        pill_w = t::space::s1;
        for (int i = 0; i < kNavCount; ++i) {
            item_w[i] = kNavIcon + 2 * kNavItemPad;
            pill_w += item_w[i] + t::space::s1;
        }
    }
    const float ph = t::size::nav_pill_h;
    const RectF pill{std::round((w_ - pill_w) / 2), (t::size::nav_h - ph) / 2, pill_w, ph};
    nav_x_ = pill.x;
    nav_->draw([&](ID2D1DeviceContext* dc) {
        zoom_context(dc, zoom_);
        if (page) {
            dc->FillRectangle(D2D1::RectF(0, 0, w_, t::size::nav_h), g_.brush(t::color::bg));
            dc->FillRectangle(D2D1::RectF(0, t::size::nav_h - 1, w_, t::size::nav_h), g_.brush(t::color::line));
            constexpr float icon = t::size::app_icon, text_x = t::size::side_pad + icon + t::space::s2;
            if (pill.x > t::size::side_pad + icon + t::space::s2)
                g_.draw_app_icon(dc, t::size::side_pad, (t::size::nav_h - icon) / 2, icon);
            if (pill.x > text_x + 80) {
                const float y = (t::size::nav_h - t::type::body_strong.size * t::type::line_height) / 2;
                text(dc, L"DVEXO", {14.0f, 600, 1.6f, false}, text_x, y, 100, t::color::text);
            }
        }
        fill_round(g_, dc, pill, t::radius::md, page ? t::color::surface : t::color::overlay_scrim);
        stroke_round(g_, dc, pill, t::radius::md, t::color::line);
        float x = pill.x + t::space::s1;
        for (int i = 0; i < kNavCount; ++i) {
            const RectF r{x, pill.y + t::space::s1, item_w[i], ph - 2 * t::space::s1};
            const bool sel = kNav[i].section == section_;
            const bool hover = hover_nav_ && hover_tag_ == static_cast<int64_t>(kNav[i].section);
            if (sel) fill_round(g_, dc, r, t::radius::sm, t::color::surface_raised);
            else if (hover) fill_round(g_, dc, r, t::radius::sm, t::color::hover_tint);
            const t::Rgba c = sel ? t::color::text : hover ? t::color::text : t::color::text_muted;
            float ix = r.x + kNavItemPad;
            draw_icon(g_, dc, kNav[i].icon, ix, r.y + (r.h - kNavIcon) / 2, kNavIcon, sel ? t::color::accent : c);
            if (!compact)
                text(dc, kNav[i].label, t::type::label, ix + kNavIcon + kNavGap,
                     r.y + (r.h - t::type::label.size * t::type::line_height) / 2, item_w[i], c);
            nav_hits_.push_back({r, sid::Nav, static_cast<int64_t>(kNav[i].section), true});
            x += item_w[i] + t::space::s1;
        }
        // Pages only: settings button at the right end of the strip.
        const RectF cog{w_ - t::size::side_pad - t::size::hit, (t::size::nav_h - t::size::hit) / 2, t::size::hit,
                         t::size::hit};
        if (page && pill.right() + t::space::s2 < cog.x) {
            constexpr auto tag = static_cast<int64_t>(Section::Settings);
            const bool sel = section_ == Section::Settings, hover = hover_nav_ && hover_tag_ == tag;
            if (hover) fill_round(g_, dc, cog, t::radius::sm, t::color::surface_raised);
            draw_icon(g_, dc, Icon::Sliders, cog.x + 6, cog.y + 6, t::size::icon,
                      sel ? t::color::accent : hover ? t::color::text : t::color::text_muted);
            nav_hits_.push_back({cog, sid::Nav, tag, true});
        }
    });
}

// ----- pages -------------------------------------------------------------------------------------

void SectionsView::draw_page() {
    if (!page_ || !on_page() || w_ <= 0) return;
    const float& scroll = scroll_[static_cast<int>(section_)];
    const float before = scroll;
    page_->draw([&](ID2D1DeviceContext* dc) {
        zoom_context(dc, zoom_);
        hits_.clear();
        missing_thumbs_.clear();
        ++draw_serial_;
        dc->FillRectangle(D2D1::RectF(0, 0, w_, h_), g_.brush(t::color::bg));
        switch (section_) {
        case Section::Duplicates: draw_dupes(dc); break;
        case Section::Ocr: draw_ocr(dc); break;
        case Section::Audio: draw_audio(dc); break;
        case Section::Settings: draw_settings(dc); break;
        case Section::Player: break;
        }
    });
    if (scroll < before) draw_page();  // the page got shorter: draw again at the corrected position
}

namespace {

// Empty-state block: icon in a soft circle, title, body lines. Returns the y below it.
float empty_block(SectionsView&, Graphics& g, ID2D1DeviceContext* dc, float cx, float y, Icon icon) {
    const float r = 28;
    dc->FillEllipse(D2D1::Ellipse({cx, y + r}, r, r), g.brush(t::color::surface_raised));
    draw_icon(g, dc, icon, cx - 12, y + r - 12, 24, t::color::accent);
    return y + 2 * r + t::space::s4;
}

std::wstring_view section_title(Section s) {
    switch (s) {
    case Section::Duplicates: return L"Duplicate finder";
    case Section::Ocr: return L"Text capture";
    case Section::Audio: return L"Audio & mini player";
    default: return L"";
    }
}

}  // namespace

void SectionsView::draw_dupes(ID2D1DeviceContext* dc) {
    const RectF c = content_rect(w_);  // full width: more columns on wide screens
    const auto& d = dupes_;
    float& scroll = scroll_[static_cast<int>(Section::Duplicates)];
    float y = c.y + t::space::s5 - scroll;
    const float top = y;

    // Header: title + summary on the left; tabs + scan button on the right.
    const bool scanning = d.state == DupesVm::State::Scanning;
    const std::wstring tab0 = std::format(L"Videos ({})", d.video_groups);
    const std::wstring tab1 = std::format(L"Images ({})", d.image_groups);
    const float tw0 = button_width(tab0, true), tw1 = button_width(tab1, true);
    const std::wstring scan_label = d.state == DupesVm::State::Empty ? L"Scan folders" : L"Scan again";
    const float scan_w = scanning ? button_width(L"Cancel scan", false) : button_width(scan_label, true);
    const float controls_w = tw0 + tw1 + 2 * t::space::s1 + t::space::s3 + scan_w;
    const bool wrap = c.w - controls_w < 340;

    text(dc, section_title(Section::Duplicates), t::type::headline, c.x, y, c.w - (wrap ? 0 : controls_w), t::color::text);
    const float sub_y = y + t::type::headline.size * t::type::line_height + 2;
    text(dc, d.summary.empty() ? L"Find exact copies and look-alike videos and photos across your folders."
                               : d.summary,
         t::type::caption, c.x, sub_y, c.w - (wrap ? 0 : controls_w + t::space::s4), t::color::text_muted);
    float cy = wrap ? sub_y + 28 : y + 4;
    float cx = wrap ? c.x : c.right() - controls_w;
    {  // segmented tabs
        const RectF seg{cx, cy, tw0 + tw1 + 2 * t::space::s1, t::size::button_h + 2 * t::space::s1};
        fill_round(g_, dc, seg, t::radius::md, t::color::surface);
        stroke_round(g_, dc, seg, t::radius::md, t::color::line);
        const RectF r0{cx + t::space::s1, cy + t::space::s1, tw0, t::size::button_h};
        const RectF r1{r0.right(), r0.y, tw1, t::size::button_h};
        for (int i = 0; i < 2; ++i) {
            const RectF& r = i == 0 ? r0 : r1;
            const bool sel = d.tab == i;
            const int id = i == 0 ? sid::DupTabVideos : sid::DupTabImages;
            const bool hover = hover_id_ == id && !hover_nav_;
            if (sel) fill_round(g_, dc, r, t::radius::sm, t::color::surface_raised);
            const t::Rgba col = sel || hover ? t::color::text : t::color::text_muted;
            draw_icon(g_, dc, i == 0 ? Icon::Play : Icon::Image, r.x + t::space::s3, r.y + 8, kNavIcon,
                      sel ? t::color::accent : col);
            text(dc, i == 0 ? tab0 : tab1, t::type::label, r.x + t::space::s3 + kNavIcon + kNavGap, r.y + 7, r.w, col);
            if (r.bottom() > t::size::nav_h) hits_.push_back({r, id, 0, true});
        }
        cx = seg.right() + t::space::s3;
    }
    if (scanning) button(dc, cx, cy + t::space::s1, L"Cancel scan", sid::DupCancelScan, 0, kSecondary);
    else button(dc, cx, cy + t::space::s1, scan_label, sid::DupScan, 0, kPrimary, !d.busy, Icon::Folder);

    y = (wrap ? cy + t::size::button_h + 2 * t::space::s1 : sub_y + 24) + t::space::s4;
    dc->FillRectangle(D2D1::RectF(c.x, y, c.right(), y + 1), g_.brush(t::color::line));
    y += t::space::s5;

    const float mid = c.x + c.w / 2;
    switch (d.state) {
    case DupesVm::State::Empty: {
        y = empty_block(*this, g_, dc, mid, y + t::space::s6, Icon::Duplicate);
        text(dc, L"Find duplicate videos and photos", t::type::title, c.x, y, c.w, t::color::text, 1,
             DWRITE_TEXT_ALIGNMENT_CENTER);
        y += 28;
        y += text(dc,
                  L"Choose one or more folders. DVEXO finds byte-identical copies and look-alikes "
                  L"(re-encoded, resized or recompressed), and recommends the best copy to keep.",
                  t::type::body, mid - 260, y, 520, t::color::text_muted, 3, DWRITE_TEXT_ALIGNMENT_CENTER);
        y += t::space::s5;
        const float bw = button_width(L"Choose folders to scan", true);
        button(dc, mid - bw / 2, y, L"Choose folders to scan", sid::DupScan, 0, kPrimary, true, Icon::Folder);
        y += t::size::button_h + t::space::s4;
        text(dc, L"Nothing is deleted without your confirmation. Removed files go to the Recycle Bin.",
             t::type::caption, c.x, y, c.w, t::color::text_faint, 1, DWRITE_TEXT_ALIGNMENT_CENTER);
        y += 24;
        break;
    }
    case DupesVm::State::Scanning: {
        const RectF card{c.x, y, c.w, 132};
        fill_round(g_, dc, card, t::radius::md, t::color::surface);
        stroke_round(g_, dc, card, t::radius::md, t::color::line);
        const float px = card.x + t::space::s4, pw = card.w - 2 * t::space::s4;
        text(dc, d.phase.empty() ? L"Starting\u2026" : d.phase, t::type::body_strong, px, card.y + t::space::s4,
             pw - 220, t::color::text);
        text(dc, d.progress_text, t::type::meta, px, card.y + t::space::s4 + 2, pw, t::color::text_muted, 1,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
        const RectF track{px, card.y + 52, pw, 4};
        fill_round(g_, dc, track, 2, t::color::line_strong);
        if (d.progress >= 0)
            fill_round(g_, dc, {track.x, track.y, track.w * static_cast<float>(std::clamp(d.progress, 0.0, 1.0)), 4},
                       2, t::color::accent);
        text(dc, d.current, t::type::caption, px, card.y + 70, pw, t::color::text_faint);
        text(dc, L"The scan pauses when you leave this page and continues when you come back.",
             t::type::caption, px, card.y + 98, pw, t::color::text_muted);
        y = card.bottom() + t::space::s5;
        break;
    }
    case DupesVm::State::Error: {
        const RectF card{c.x, y, c.w, 120};
        fill_round(g_, dc, card, t::radius::md, t::color::surface);
        stroke_round(g_, dc, card, t::radius::md, t::color::danger_line);
        text(dc, L"The scan did not finish", t::type::body_strong, card.x + 16, card.y + 16, card.w - 32,
             t::color::danger);
        text(dc, d.error, t::type::body, card.x + 16, card.y + 42, card.w - 32, t::color::text_muted, 2);
        button(dc, card.x + 16, card.bottom() - 16 - t::size::button_h, L"Try again", sid::DupScan, 0, kSecondary);
        y = card.bottom() + t::space::s5;
        break;
    }
    case DupesVm::State::Results: {
        if (d.group_sizes.empty()) {
            y = empty_block(*this, g_, dc, mid, y + t::space::s6, d.cancelled ? Icon::Duplicate : Icon::Check);
            text(dc, d.cancelled ? L"Scan cancelled" : d.tab == 0 ? L"No duplicate videos found" : L"No duplicate images found", t::type::title, c.x, y,
                 c.w, t::color::text, 1, DWRITE_TEXT_ALIGNMENT_CENTER);
            y += 28;
            text(dc, d.cancelled ? L"Not every file was compared. Nothing was changed." : L"Switch tabs, or scan other folders.", t::type::body, c.x, y, c.w, t::color::text_muted, 1,
                 DWRITE_TEXT_ALIGNMENT_CENTER);
            y += 40;
            break;
        }
        const float bar_y = y - t::space::s3;
        y = bar_y + kDupBarH + t::space::s3;
        if (!d.failures.empty()) {
            const float line = t::type::caption.size * t::type::line_height + 4;
            const RectF box{c.x, y, c.w, 60 + line * static_cast<float>(d.failures.size())};
            fill_round(g_, dc, box, t::radius::md, t::color::surface);
            stroke_round(g_, dc, box, t::radius::md, t::color::danger_line);
            text(dc, std::format(L"{} file{} could not be moved", d.failures.size(), d.failures.size() == 1 ? L"" : L"s"),
                 t::type::body_strong, box.x + t::space::s4, box.y + 14, box.w - 160, t::color::danger);
            const float bw = button_width(L"Dismiss", false);
            button(dc, box.right() - t::space::s3 - bw, box.y + t::space::s2, L"Dismiss", sid::DupDismissFailures, 0, kGhost);
            float ly = box.y + 44;
            for (const auto& f : d.failures) {
                if (ly > 0 && ly < h_)
                    text(dc, f, t::type::caption, box.x + t::space::s4, ly, box.w - 2 * t::space::s4, t::color::text_muted);
                ly += line;
            }
            y = box.bottom() + t::space::s5;
        }
        y = draw_dup_groups(dc, c, y);
        draw_dup_toolbar(dc, bar_y);  // last: it covers cards scrolled underneath
        break;
    }
    }
    content_h_ = y - top + t::space::s6;  // y and top both include the scroll offset
    const float max_scroll = std::max(0.0f, content_h_ - (h_ - t::size::nav_h) + t::space::s5);
    if (scroll > max_scroll) scroll = max_scroll;

    if (d.confirm) draw_confirm(dc, *d.confirm);
}

// Groups sit side by side while they fit, so a wide window shows several groups per row.
float SectionsView::draw_dup_groups(ID2D1DeviceContext* dc, const RectF& c, float y) {
    const auto& d = dupes_;
    const float gap = t::space::s4;
    const int fit = std::max(1, static_cast<int>((c.w + gap) / (t::size::card_min_w + gap)));
    struct Block {
        int col, row, span;
    };
    std::vector<Block> blocks;
    std::vector<int> row_lines;  // lines of cards in each row of groups
    int cols = 1, used = 0;
    for (const int n : d.group_sizes) {
        const int span = std::clamp(n, 1, fit);
        if (row_lines.empty() || used + span > fit) {
            row_lines.push_back(0);
            used = 0;
        }
        blocks.push_back({used, static_cast<int>(row_lines.size()) - 1, span});
        used += span;
        cols = std::max(cols, used);
        row_lines.back() = std::max(row_lines.back(), (n + span - 1) / span);
    }
    const float cw =
        std::min(t::size::card_max_w, (c.w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
    const float thumb_h = std::round((cw - 2 * t::space::s3) * 9.0f / 16.0f);
    const float card_h = thumb_h + 178;
    constexpr float head_h = 62;
    std::vector<float> row_y;
    for (const int lines : row_lines) {
        row_y.push_back(y);
        y += head_h + static_cast<float>(lines) * (card_h + gap) + t::space::s3;
    }
    for (size_t gi = 0; gi < d.group_sizes.size(); ++gi) {
        const Block& b = blocks[gi];
        const float gx = c.x + static_cast<float>(b.col) * (cw + gap), gy = row_y[static_cast<size_t>(b.row)];
        const float gw = static_cast<float>(b.span) * (cw + gap) - gap;
        const int n = d.group_sizes[gi];
        const int lines = (n + b.span - 1) / b.span;
        if (gy > h_ || gy + head_h + static_cast<float>(lines) * (card_h + gap) < t::size::nav_h) continue;
        const DupGroupVm grp = d.group(static_cast<int>(gi));
        // Group header: title and match, then details and the group action.
        const float mw = text_w(grp.match_label, t::type::label) + 2 * t::space::s3;
        const float title_w = std::min(text_w(grp.title, t::type::title) + 1, gw - mw - t::space::s3);
        text(dc, grp.title, t::type::title, gx, gy, title_w, t::color::text);
        const RectF pill{gx + title_w + t::space::s3, gy, mw, 22};
        fill_round(g_, dc, pill, t::radius::pill, t::color::accent_soft);
        text(dc, grp.match_label, {12.5f, 500, 0.1f, true}, pill.x + t::space::s3, pill.y + 3, mw, t::color::accent);
        float right = gx + gw;
        if (grp.removable > 0) {
            const std::wstring lbl = std::format(L"Recycle {} other{}", grp.removable, grp.removable == 1 ? L"" : L"s");
            right -= button_width(lbl, false);
            button(dc, right, gy + 24, lbl, sid::DupRecycleGroup, static_cast<int64_t>(gi), kGhost, !d.busy);
        }
        text(dc, grp.right_label, t::type::meta, gx, gy + 31, right - gx - t::space::s2, t::color::text_muted);

        for (int i = 0; i < n; ++i) {
            const RectF card{gx + static_cast<float>(i % b.span) * (cw + gap),
                             gy + head_h + static_cast<float>(i / b.span) * (card_h + gap), cw, card_h};
            if (card.bottom() < t::size::nav_h || card.y > h_) continue;
            draw_dup_card(dc, card, thumb_h, d.item(static_cast<int>(gi), i), pack_item(static_cast<int>(gi), i));
        }
    }
    return y;
}

void SectionsView::draw_dup_toolbar(ID2D1DeviceContext* dc, float natural_y) {
    const auto& d = dupes_;
    const RectF c = content_rect(w_);
    const float y = std::max(natural_y, t::size::nav_h);
    const RectF bar{0, y, w_, kDupBarH};
    dc->FillRectangle(bar.d2d(), g_.brush(t::color::bg));
    if (y > natural_y)
        dc->FillRectangle(D2D1::RectF(0, bar.bottom() - 1, w_, bar.bottom()), g_.brush(t::color::line));
    hits_.push_back({bar, sid::None, 0, false});  // clicks here never reach the cards below
    const float by = y + (kDupBarH - t::size::button_h) / 2;
    const float ty = y + (kDupBarH - t::type::body.size * t::type::line_height) / 2;
    if (d.busy) {
        const float bw = button_width(L"Stop", false);
        button(dc, c.right() - bw, by, L"Stop", sid::DupStop, 0, kSecondary);
        const float pw = c.w - bw - t::space::s4;
        text(dc, std::format(L"Moving {} of {} to the Recycle Bin \u00B7 {}", d.moving_done + 1, d.moving_total, d.moving_name),
             t::type::body, c.x, ty - 5, pw, t::color::text);
        const RectF track{c.x, bar.bottom() - 11, pw, 4};
        fill_round(g_, dc, track, 2, t::color::line_strong);
        const float f = d.moving_total > 0 ? static_cast<float>(d.moving_done) / static_cast<float>(d.moving_total) : 0.0f;
        if (f > 0) fill_round(g_, dc, {track.x, track.y, track.w * f, track.h}, 2, t::color::accent);
        return;
    }
    const float sw = button(dc, c.x, by, d.all_selected ? L"Deselect all" : L"Select all", sid::DupSelectAll, 0,
                            kSecondary, true, d.all_selected ? Icon::Close : Icon::Check);
    float right = c.right();
    if (d.selected > 0) {
        const std::wstring lbl = std::format(L"Delete selected ({})", d.selected);
        right -= button_width(lbl, false);
        button(dc, right, by, lbl, sid::DupDeleteSelected, 0, kDangerSolid);
    }
    text(dc,
         d.selected > 0 ? std::wstring_view(d.selected_text)
                        : std::wstring_view(L"Click a card to select it. Select all leaves the best copy of each group."),
         t::type::body, c.x + sw + t::space::s4, ty, right - c.x - sw - 2 * t::space::s4,
         d.selected > 0 ? t::color::text : t::color::text_muted);
}

void SectionsView::draw_dup_card(ID2D1DeviceContext* dc, const RectF& card, float thumb_h, const DupItemVm& it,
                                 int64_t tag) {
    const auto& d = dupes_;
    const bool can_select = !it.removed && !d.busy;
    const bool over = hover_tag_ == tag && !hover_nav_;
    fill_round(g_, dc, card, t::radius::md, t::color::surface);
    if (it.selected) fill_round(g_, dc, card, t::radius::md, t::color::accent_soft);
    const bool strong = it.selected || (it.best && !it.removed);
    stroke_round(g_, dc, card, t::radius::md,
                 strong                                      ? t::color::accent
                 : over && hover_id_ == sid::DupSelect ? t::color::line_strong
                                                             : t::color::line,
                 it.selected ? 2.0f : it.best ? 1.5f : 1.0f);
    if (can_select) hits_.push_back({card, sid::DupSelect, tag, true});  // the buttons below come on top

    const float px = card.x + t::space::s3, pw = card.w - 2 * t::space::s3;
    const RectF th{px, card.y + t::space::s3, pw, thumb_h};
    fill_round(g_, dc, th, t::radius::sm, t::color::surface_raised);
    if (it.thumb_key && images_.contains(it.thumb_key)) {
        dc->PushAxisAlignedClip(th.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        image_cover(dc, it.thumb_key, th, false);
        dc->PopAxisAlignedClip();
    } else {
        missing_thumbs_.push_back(tag);
        draw_icon(g_, dc, d.tab == 0 ? Icon::Play : Icon::Image, th.x + th.w / 2 - 12, th.y + th.h / 2 - 12, 24,
                  t::color::text_faint);
    }
    if (!it.badge.empty()) {
        const float bw = text_w(it.badge, t::type::label) + 2 * t::space::s2;
        const RectF b{th.x + t::space::s2, th.y + t::space::s2, bw, 22};
        fill_round(g_, dc, b, t::radius::sm, it.best ? t::color::accent : t::color::overlay_scrim);
        text(dc, it.badge, t::type::label, b.x + t::space::s2, b.y + 3, bw, it.best ? t::color::accent_on : t::color::text);
    }
    if (!it.removed) {
        const float k = t::size::checkbox;
        const RectF box{th.right() - t::space::s2 - k, th.y + t::space::s2, k, k};
        fill_round(g_, dc, box, t::radius::sm, it.selected ? t::color::accent : t::color::overlay_scrim);
        if (it.selected) draw_icon(g_, dc, Icon::Check, box.x + 3, box.y + 3, k - 6, t::color::accent_on);
        else stroke_round(g_, dc, box, t::radius::sm, t::color::text, 1.5f);
        // Open the file in the player.
        const float r = t::size::hit / 2;
        const RectF play{th.right() - t::space::s2 - 2 * r, th.bottom() - t::space::s2 - 2 * r, 2 * r, 2 * r};
        const bool hot = over && hover_id_ == sid::DupPlay;
        dc->FillEllipse(D2D1::Ellipse({play.x + r, play.y + r}, r, r),
                        g_.brush(hot ? t::color::accent : t::color::overlay_scrim));
        draw_icon(g_, dc, d.tab == 0 ? Icon::Play : Icon::ZoomIn, play.x + r - 8, play.y + r - 8, 16,
                  hot ? t::color::accent_on : t::color::text);
        hits_.push_back({play, sid::DupPlay, tag, true});
    }
    float ty = th.bottom() + 10;
    text(dc, it.name, t::type::body_strong, px, ty, pw, t::color::text);
    ty += 22;
    text(dc, it.meta, t::type::meta, px, ty, pw, t::color::text_muted);
    ty += 22;
    text(dc, it.path, t::type::caption, px, ty, pw, t::color::text_faint, 2);
    // Footer.
    const float fy = card.bottom() - t::space::s3 - t::size::button_h;
    dc->FillRectangle(D2D1::RectF(px, fy - 10, px + pw, fy - 9), g_.brush(t::color::line));
    button(dc, px, fy, L"Open folder", sid::DupOpenFolder, tag, kSecondary, true, Icon::Folder);
    const float right_x = px + button_width(L"Open folder", true) + t::space::s2;
    const float avail = px + pw - right_x;
    if (it.removed || it.failed) {
        text(dc, it.status, t::type::label, right_x, fy + 7, avail, it.failed ? t::color::danger : t::color::text_muted, 1,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
    } else if (it.best) {
        text(dc, it.note, t::type::label, right_x, fy + 7, avail, t::color::accent, 1, DWRITE_TEXT_ALIGNMENT_TRAILING);
    } else {
        const std::wstring_view lbl = avail > button_width(L"Move to Recycle Bin", false)
                                          ? std::wstring_view(L"Move to Recycle Bin")
                                          : std::wstring_view(L"Recycle");
        const float bw = button_width(lbl, false);
        button(dc, px + pw - bw, fy, lbl, sid::DupRecycle, tag, kDestructive, !d.busy);
    }
    if (it.removed) {  // dim a moved card until the list refreshes
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(card.x, card.y, card.right(), fy - 12), t::radius::md,
                                                   t::radius::md),
                                 g_.brush(t::color::removed_veil));
    }
}

void SectionsView::draw_confirm(ID2D1DeviceContext* dc, const ConfirmVm& cf) {
    hits_.clear();  // modal: only the dialog is interactive
    dc->FillRectangle(D2D1::RectF(0, 0, w_, h_), g_.brush(t::color::dialog_scrim));
    const float dw = std::min(t::size::dialog_w, w_ - 2 * t::space::s4);
    const float line = t::type::body.size * t::type::line_height;
    const float dh = 24 + 28 + 8 + line * static_cast<float>(cf.lines.size()) + 24 + t::size::button_h + 20;
    const RectF r{(w_ - dw) / 2, std::max(t::size::nav_h + 16, (h_ - dh) / 2), dw, dh};
    // Soft stacked shadow (same recipe as popovers), then the card.
    for (int i = 3; i >= 1; --i) {
        const float s = static_cast<float>(i) * 4;
        fill_round(g_, dc, {r.x - s / 2, r.y + s, r.w + s, r.h}, t::radius::lg + s / 2,
                   t::color::shadow);
    }
    fill_round(g_, dc, r, t::radius::lg, t::color::surface_raised);
    stroke_round(g_, dc, r, t::radius::lg, t::color::line_strong);
    float y = r.y + 24;
    text(dc, cf.title, t::type::title, r.x + 24, y, r.w - 48, t::color::text);
    y += 36;
    for (const auto& l : cf.lines) {
        text(dc, l, t::type::body, r.x + 24, y, r.w - 48, t::color::text_muted);
        y += line;
    }
    const float by = r.bottom() - 20 - t::size::button_h;
    const float cw = button_width(cf.confirm_label, false);
    const float kw = button_width(L"Cancel", false);
    button(dc, r.right() - 24 - cw, by, cf.confirm_label, sid::DupConfirm, 0, cf.destructive ? kDangerSolid : kPrimary);
    button(dc, r.right() - 24 - cw - t::space::s2 - kw, by, L"Cancel", sid::DupConfirmCancel, 0, kSecondary);
}

void SectionsView::draw_ocr(ID2D1DeviceContext* dc) {
    const RectF c = content_rect();
    const auto& o = ocr_;
    float y = c.y + t::space::s5;
    const float cap_w = button_width(L"Capture current frame", true), open_w = button_width(L"Open image\u2026", true);
    const float controls_w = cap_w + t::space::s2 + open_w;
    const bool wrap = c.w - controls_w < 340;
    text(dc, section_title(Section::Ocr), t::type::headline, c.x, y, c.w, t::color::text);
    const float sub_y = y + t::type::headline.size * t::type::line_height + 2;
    text(dc, L"Read text from the current video frame or from an image. Runs offline with Windows OCR.",
         t::type::caption, c.x, sub_y, c.w - (wrap ? 0 : controls_w + 16), t::color::text_muted);
    float bx = wrap ? c.x : c.right() - controls_w;
    const float by = wrap ? sub_y + 28 : y + 4;
    button(dc, bx, by, L"Capture current frame", sid::OcrCapture, 0, kPrimary, o.can_capture && !o.busy, Icon::Camera);
    button(dc, bx + cap_w + t::space::s2, by, L"Open image\u2026", sid::OcrOpenImage, 0, kSecondary, !o.busy,
           Icon::Image);
    y = (wrap ? by + t::size::button_h : sub_y + 24) + t::space::s4;
    dc->FillRectangle(D2D1::RectF(c.x, y, c.right(), y + 1), g_.brush(t::color::line));
    y += t::space::s5;

    const float body_h = std::max(300.0f, h_ - y - t::space::s5);
    const bool stack = c.w < 760;
    const float lw = stack ? c.w : std::round(c.w * 0.6f);
    const float img_h = stack ? std::min(body_h * 0.55f, lw * 0.6f) : body_h - 28;
    const RectF left{c.x, y, lw, img_h};
    const RectF right = stack ? RectF{c.x, left.bottom() + 40, c.w, std::max(220.0f, h_ - left.bottom() - 64)}
                              : RectF{left.right() + t::space::s4, y, c.w - lw - t::space::s4, body_h};

    // Left: image with line boxes and the selected region.
    fill_round(g_, dc, left, t::radius::md, t::color::surface);
    stroke_round(g_, dc, left, t::radius::md, t::color::line);
    ocr_img_rect_ = {};
    if (o.has_image && images_.contains(o.image_key) && o.img_w > 0 && o.img_h > 0) {
        const RectF area{left.x + 12, left.y + 12, left.w - 24, left.h - 24};
        const float s = std::min(area.w / static_cast<float>(o.img_w), area.h / static_cast<float>(o.img_h));
        const float iw = static_cast<float>(o.img_w) * s, ih = static_cast<float>(o.img_h) * s;
        ocr_img_rect_ = {area.x + (area.w - iw) / 2, area.y + (area.h - ih) / 2, iw, ih};
        image_cover(dc, o.image_key, ocr_img_rect_, true);
        auto to_screen = [&](const RectF& b) {
            return RectF{ocr_img_rect_.x + b.x * s, ocr_img_rect_.y + b.y * s, b.w * s, b.h * s};
        };
        for (size_t i = 0; i < o.boxes.size(); ++i) {
            const bool hl = hover_id_ == sid::OcrLine && hover_tag_ == static_cast<int64_t>(i);
            const RectF b = to_screen(o.boxes[i]);
            if (hl) dc->FillRectangle(b.d2d(), g_.brush(t::color::accent_soft));
            dc->DrawRectangle(b.d2d(), g_.brush(hl ? t::color::accent : t::color::accent_line), 1.0f);
        }
        if (region_drag_) {
            const RectF r{std::min(rx0_, rx1_), std::min(ry0_, ry1_), std::abs(rx1_ - rx0_), std::abs(ry1_ - ry0_)};
            dc->FillRectangle(r.d2d(), g_.brush(t::color::accent_soft));
            dc->DrawRectangle(r.d2d(), g_.brush(t::color::accent), t::size::focus_ring);
        } else if (o.region) {
            const RectF r = to_screen(*o.region);
            dc->DrawRectangle(r.d2d(), g_.brush(t::color::accent), t::size::focus_ring);
        }
        hits_.push_back({ocr_img_rect_, sid::OcrImage, 0, !o.busy});
        const std::wstring hint = o.region ? L"Reading the selected area. Drag again to change it."
                                           : L"Drag on the image to read only part of it.";
        text(dc, o.source.empty() ? hint : o.source + L"  \u00B7  " + hint, t::type::caption, left.x,
             left.bottom() + 8, left.w - (o.region ? 140 : 0), t::color::text_muted);
        if (o.region) {
            const float bw = button_width(L"Use whole image", false);
            button(dc, left.right() - bw, left.bottom() + 2, L"Use whole image", sid::OcrWhole, 0, kGhost, !o.busy);
        }
    } else {
        float ey = empty_block(*this, g_, dc, left.x + left.w / 2, left.y + left.h / 2 - 80, Icon::TextScan);
        text(dc, L"Capture a frame or open an image", t::type::title, left.x, ey, left.w, t::color::text, 1,
             DWRITE_TEXT_ALIGNMENT_CENTER);
        ey += 28;
        text(dc,
             o.can_capture ? L"\u201CCapture current frame\u201D reads what the player is showing right now."
                           : L"Play a video in the Player section to capture its frames.",
             t::type::body, left.x + 24, ey, left.w - 48, t::color::text_muted, 2, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // Right: recognized text.
    fill_round(g_, dc, right, t::radius::md, t::color::surface);
    stroke_round(g_, dc, right, t::radius::md, t::color::line);
    float ry = right.y + t::space::s4;
    const float px = right.x + t::space::s4, pw = right.w - 2 * t::space::s4;
    text(dc, L"RECOGNIZED TEXT", {11.5f, 600, 1.0f, false}, px, ry, pw, t::color::text_faint);
    text(dc, o.busy ? L"Reading\u2026" : o.status, t::type::caption, px, ry, pw, t::color::text_muted, 1,
         DWRITE_TEXT_ALIGNMENT_TRAILING);
    ry += 28;
    const float list_bottom = right.bottom() - t::space::s4 - t::size::button_h - t::space::s5 - 18;
    if (!o.error.empty()) {
        ry += text(dc, o.error, t::type::body, px, ry, pw, t::color::text_muted, 12) + 8;
    } else if (o.lines.empty()) {
        text(dc, o.has_image ? (o.busy ? L"" : L"No text found in this image.") : L"Text appears here.",
             t::type::body, px, ry, pw, t::color::text_faint);
    } else {
        for (size_t i = 0; i < o.lines.size(); ++i) {
            const float lh = 30;
            if (ry + lh > list_bottom) {
                text(dc, std::format(L"+ {} more lines (included in Copy text)", o.lines.size() - i), t::type::caption,
                     px, ry + 6, pw, t::color::text_faint);
                break;
            }
            const RectF row{px - 8, ry, pw + 16, lh};
            const bool hover = hover_id_ == sid::OcrLine && hover_tag_ == static_cast<int64_t>(i) && !hover_nav_;
            if (hover) fill_round(g_, dc, row, t::radius::sm, t::color::surface_raised);
            text(dc, o.lines[i], t::type::body, px, ry + 5, pw - (hover ? 48 : 0), t::color::text);
            if (hover) text(dc, L"Copy", t::type::caption, px, ry + 7, pw, t::color::accent, 1, DWRITE_TEXT_ALIGNMENT_TRAILING);
            hits_.push_back({row, sid::OcrLine, static_cast<int64_t>(i), true});
            ry += lh;
        }
    }
    const float fy = right.bottom() - t::space::s4 - t::size::button_h - 18;
    const bool has = !o.lines.empty() && !o.busy;
    const float w1 = button(dc, px, fy, L"Copy text", sid::OcrCopy, 0, kPrimary, has);
    button(dc, px + w1 + t::space::s2, fy, L"Copy as one line", sid::OcrCopyLine, 0, kSecondary, has);
    text(dc, o.languages, t::type::caption, px, fy + t::size::button_h + 6, pw, t::color::text_faint);
    content_h_ = h_;
}

void SectionsView::draw_audio(ID2D1DeviceContext* dc) {
    const RectF c = content_rect();
    const auto& a = audio_;
    float& scroll = scroll_[static_cast<int>(Section::Audio)];
    float y = c.y + t::space::s5 - scroll;
    const float top = y;
    text(dc, section_title(Section::Audio), t::type::headline, c.x, y, c.w, t::color::text);
    text(dc, L"Listen with a calm, focused view, or shrink playback to a small always-on-top window.",
         t::type::caption, c.x, y + t::type::headline.size * t::type::line_height + 2, c.w, t::color::text_muted);
    y += 56 + t::space::s4;
    dc->FillRectangle(D2D1::RectF(c.x, y, c.right(), y + 1), g_.brush(t::color::line));
    y += t::space::s5;

    const bool stack = c.w < 680;
    const float art = stack ? std::min(c.w, 260.0f) : std::min(300.0f, std::round(c.w * 0.34f));
    const RectF art_r{c.x, y, art, art};
    fill_round(g_, dc, art_r, t::radius::md, t::color::surface_raised);
    if (a.art_key && images_.contains(a.art_key)) {
        dc->PushAxisAlignedClip(art_r.d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        image_cover(dc, a.art_key, art_r, false);
        dc->PopAxisAlignedClip();
    } else {
        draw_icon(g_, dc, Icon::AudioTrack, art_r.x + art / 2 - 28, art_r.y + art / 2 - 28, 56, t::color::text_faint);
    }
    stroke_round(g_, dc, art_r, t::radius::md, t::color::line);

    const float rx = stack ? c.x : art_r.right() + t::space::s6;
    float ry = stack ? art_r.bottom() + t::space::s5 : y + t::space::s2;
    const float rw = c.right() - rx;
    if (!a.has_media) {
        text(dc, L"NOTHING PLAYING", {11.5f, 600, 1.0f, false}, rx, ry, rw, t::color::text_faint);
        ry += 26;
        text(dc, L"Open music or a video to start", t::type::title, rx, ry, rw, t::color::text);
        ry += 32;
        text(dc, L"Audio files show their cover art here. Videos keep playing in the Player section.", t::type::body,
             rx, ry, rw, t::color::text_muted, 2);
        ry += 52;
        button(dc, rx, ry, L"Open file\u2026", sid::AudOpen, 0, kPrimary, true, Icon::Folder);
        ry += t::size::button_h;
    } else {
        text(dc, L"NOW PLAYING", {11.5f, 600, 1.0f, false}, rx, ry, rw, t::color::text_faint);
        ry += 24;
        ry += text(dc, a.title, t::type::headline, rx, ry, rw, t::color::text, 2) + 4;
        std::wstring by = a.artist;
        if (!a.album.empty()) by += (by.empty() ? L"" : L" \u00B7 ") + a.album;
        if (!by.empty()) {
            text(dc, by, t::type::body, rx, ry, rw, t::color::text_muted);
            ry += 24;
        }
        if (!a.format.empty()) {
            text(dc, a.format, t::type::meta, rx, ry, rw, t::color::text_faint);
            ry += 22;
        }
        ry += t::space::s4;
        // Seek bar + times.
        const double frac = a.duration > 0 ? a.time / a.duration : 0.0;
        slider(dc, {rx, ry, rw, 20}, frac, sid::AudSeek);
        ry += 22;
        auto fmt = [](double s) {
            const auto v = static_cast<long long>(std::max(0.0, s));
            return v >= 3600 ? std::format(L"{}:{:02}:{:02}", v / 3600, (v / 60) % 60, v % 60)
                             : std::format(L"{:02}:{:02}", v / 60, v % 60);
        };
        text(dc, fmt(a.time), t::type::time, rx, ry, rw, t::color::text_muted);
        text(dc, fmt(a.duration), t::type::time, rx, ry, rw, t::color::text_muted, 1, DWRITE_TEXT_ALIGNMENT_TRAILING);
        ry += 30;
        // Transport.
        const float s = 40;
        float tx = rx;
        icon_button(dc, {tx, ry + 4, s, s}, Icon::Shuffle, sid::AudShuffle, 0, a.shuffle);
        tx += s + t::space::s2;
        icon_button(dc, {tx, ry + 4, s, s}, Icon::Prev, sid::AudPrev, 0);
        tx += s + t::space::s2;
        {
            const RectF pr{tx, ry, 48, 48};
            const bool hover = hover_id_ == sid::AudPlay && !hover_nav_;
            dc->FillEllipse(D2D1::Ellipse({pr.x + 24, pr.y + 24}, 24, 24),
                            g_.brush(hover ? t::color::accent_hover : t::color::accent));
            draw_icon(g_, dc, a.paused ? Icon::Play : Icon::Pause, pr.x + 12, pr.y + 12, 24, t::color::accent_on);
            hits_.push_back({pr, sid::AudPlay, 0, true});
            tx += 48 + t::space::s2;
        }
        icon_button(dc, {tx, ry + 4, s, s}, Icon::Next, sid::AudNext, 0);
        tx += s + t::space::s2;
        icon_button(dc, {tx, ry + 4, s, s}, a.repeat == 2 ? Icon::RepeatOne : Icon::Repeat, sid::AudRepeat, 0,
                    a.repeat != 0);
        ry += 48 + t::space::s4;
        // Volume + speed.
        icon_button(dc, {rx, ry, 32, 32}, a.mute || a.volume <= 0 ? Icon::Mute : a.volume < 50 ? Icon::VolumeLow : Icon::Volume,
                    sid::AudMute, 0);
        const float vw = std::min(180.0f, rw - 160);
        // 0..100 %; the 100–200 % boost stays on the player bar's volume slider.
        slider(dc, {rx + 40, ry + 6, vw, 20}, a.mute ? 0.0 : std::min(a.volume, 100.0) / 100.0, sid::AudVolume);
        text(dc, a.mute ? std::wstring(L"Muted") : std::format(L"{:.0f}%", a.volume), t::type::meta, rx + 48 + vw, ry + 8,
             60, t::color::text_muted);
        button(dc, rx + 48 + vw + 56, ry, format_speed(a.speed), sid::AudSpeed, 0, kSecondary);
        ry += 32 + t::space::s5;
        const float mw = button(dc, rx, ry, L"Mini player", sid::AudMini, 0, kSecondary, true, Icon::Minimize);
        button(dc, rx + mw + t::space::s2, ry, L"Open file\u2026", sid::AudOpen, 0, kGhost, true, Icon::Folder);
        ry += t::size::button_h;
    }
    y = std::max(stack ? ry : art_r.bottom(), ry) + t::space::s6;

    // Queue.
    if (!a.queue.empty()) {
        text(dc, std::format(L"QUEUE \u00B7 {} ITEM{}", a.queue.size(), a.queue.size() == 1 ? L"" : L"S"),
             {11.5f, 600, 1.0f, false}, c.x, y, c.w, t::color::text_faint);
        y += 28;
        for (size_t i = 0; i < a.queue.size(); ++i) {
            const RectF row{c.x, y, c.w, 36};
            if (row.bottom() > t::size::nav_h && row.y < h_) {
                const bool cur = static_cast<int>(i) == a.current;
                const bool hover = hover_id_ == sid::AudQueue && hover_tag_ == static_cast<int64_t>(i) && !hover_nav_;
                if (cur) fill_round(g_, dc, row, t::radius::sm, t::color::accent_soft);
                else if (hover) fill_round(g_, dc, row, t::radius::sm, t::color::surface);
                text(dc, std::format(L"{}", i + 1), t::type::meta, row.x + 12, row.y + 10, 28,
                     cur ? t::color::accent : t::color::text_faint);
                text(dc, a.queue[i], t::type::body, row.x + 48, row.y + 8, row.w - 60,
                     cur ? t::color::accent : t::color::text);
                hits_.push_back({row, sid::AudQueue, static_cast<int64_t>(i), true});
            }
            y += 38;
        }
    }
    content_h_ = y - top + t::space::s6;  // y and top both include the scroll offset
    const float max_scroll = std::max(0.0f, content_h_ - (h_ - t::size::nav_h) + t::space::s5);
    if (scroll > max_scroll) scroll = max_scroll;
}

// ----- input -------------------------------------------------------------------------------------

const SectionsView::Hit* SectionsView::hit_at(float x, float y) const {
    if (on_page() || (nav_enabled_ && nav_shown_player_))
        for (const auto& h : nav_hits_)
            if (h.r.contains(x, y)) return &h;
    if (!on_page() || y < t::size::nav_h) return nullptr;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
        if (it->r.contains(x, y)) return &*it;
    return nullptr;
}

bool SectionsView::hit_test(float x, float y) const {
    if (on_page()) return true;
    if (!nav_enabled_ || !nav_shown_player_) return false;
    for (const auto& h : nav_hits_)
        if (h.r.contains(x, y)) return true;
    return false;
}

bool SectionsView::hover_clickable() const { return hover_id_ != sid::None; }

void SectionsView::redraw_hover_target() {
    draw_nav();
    if (on_page()) draw_page();
    g_.commit();
}

SectionEvent SectionsView::pointer_move(float x, float y) {
    x /= zoom_;  // window DIPs to page units
    y /= zoom_;
    if (region_drag_) {
        rx1_ = std::clamp(x, ocr_img_rect_.x, ocr_img_rect_.right());
        ry1_ = std::clamp(y, ocr_img_rect_.y, ocr_img_rect_.bottom());
        draw_page();
        g_.commit();
        return {};
    }
    if (drag_id_ != sid::None) {
        SectionEvent ev{SectionEvent::Kind::Drag, drag_id_};
        ev.value = std::clamp((x - drag_rect_.x) / std::max(1.0f, drag_rect_.w), 0.0f, 1.0f);
        drag_value_ = ev.value;
        draw_page();
        g_.commit();
        return ev;
    }
    const Hit* h = hit_at(x, y);
    const bool nav = h && h->id == sid::Nav;
    const int id = h && h->enabled ? h->id : sid::None;
    const int64_t tag = h ? h->tag : 0;
    if (id != hover_id_ || tag != hover_tag_ || nav != hover_nav_) {
        hover_id_ = id;
        hover_tag_ = tag;
        hover_nav_ = nav;
        redraw_hover_target();
    }
    return {};
}

SectionEvent SectionsView::pointer_down(float x, float y) {
    x /= zoom_;  // window DIPs to page units
    y /= zoom_;
    const Hit* h = hit_at(x, y);
    press_id_ = sid::None;
    if (!h || !h->enabled) return {};
    if (h->id == sid::AudSeek || h->id == sid::AudVolume) {
        drag_id_ = h->id;
        drag_rect_ = h->r;
        SectionEvent ev{SectionEvent::Kind::Drag, drag_id_};
        ev.value = std::clamp((x - drag_rect_.x) / std::max(1.0f, drag_rect_.w), 0.0f, 1.0f);
        drag_value_ = ev.value;
        draw_page();
        g_.commit();
        return ev;
    }
    if (h->id == sid::OcrImage) {
        region_drag_ = true;
        rx0_ = rx1_ = x;
        ry0_ = ry1_ = y;
        return {};
    }
    press_id_ = h->id;
    press_tag_ = h->tag;
    return {};
}

SectionEvent SectionsView::pointer_up(float x, float y) {
    x /= zoom_;  // window DIPs to page units
    y /= zoom_;
    if (region_drag_) {
        region_drag_ = false;
        const RectF r{std::min(rx0_, rx1_), std::min(ry0_, ry1_), std::abs(rx1_ - rx0_), std::abs(ry1_ - ry0_)};
        draw_page();
        g_.commit();
        if (r.w < 6 || r.h < 6 || ocr_img_rect_.w <= 0 || ocr_.img_w <= 0) return {};
        const float s = static_cast<float>(ocr_.img_w) / ocr_img_rect_.w;
        SectionEvent ev{SectionEvent::Kind::RegionSelected, sid::OcrImage};
        ev.rect = {(r.x - ocr_img_rect_.x) * s, (r.y - ocr_img_rect_.y) * s, r.w * s, r.h * s};
        return ev;
    }
    if (drag_id_ != sid::None) {
        SectionEvent ev{SectionEvent::Kind::Drag, drag_id_};
        ev.value = std::clamp((x - drag_rect_.x) / std::max(1.0f, drag_rect_.w), 0.0f, 1.0f);
        ev.final = true;
        drag_id_ = sid::None;
        draw_page();
        g_.commit();
        return ev;
    }
    const Hit* h = hit_at(x, y);
    const int pressed = press_id_;
    press_id_ = sid::None;
    if (!h || !h->enabled || h->id != pressed || h->tag != press_tag_) return {};
    SectionEvent ev{SectionEvent::Kind::Click, h->id, h->tag};
    ev.rect = {h->r.x * zoom_, h->r.y * zoom_, h->r.w * zoom_, h->r.h * zoom_};
    return ev;
}

void SectionsView::pointer_leave() {
    if (hover_id_ != sid::None || hover_nav_) {
        hover_id_ = sid::None;
        hover_nav_ = false;
        redraw_hover_target();
    }
}

bool SectionsView::scroll_by(float dy) {
    if (!on_page() || (section_ == Section::Duplicates && dupes_.confirm)) return false;
    float& s = scroll_[static_cast<int>(section_)];
    const float max_scroll = std::max(0.0f, content_h_ - (h_ - t::size::nav_h) + t::space::s5);
    const float ns = std::clamp(s + dy, 0.0f, max_scroll);
    if (ns == s) return true;
    s = ns;
    draw_page();
    g_.commit();
    return true;
}

bool SectionsView::wheel(float, float, float delta) {
    if (!on_page()) return false;
    return scroll_by(-delta / 120.0f * 72.0f);
}

}  // namespace dvexo::ui
