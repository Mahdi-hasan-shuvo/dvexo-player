#include "ui/overlay.h"

#include "common/clock.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace dvexo::ui {
namespace t = tokens;

namespace {

constexpr int kZEmpty = 0, kZTop = 10, kZBottom = 20, kZPreview = 30, kZOsd = 40, kZSelect = 45, kZMenu = 50;

void fill_round(Graphics& g, ID2D1DeviceContext* dc, const RectF& r, float radius, const t::Rgba& c) {
    dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), g.brush(c));
}

void draw_text(Graphics& g, ID2D1DeviceContext* dc, std::wstring_view text, const t::type::Style& s, float x,
               float y, float max_w, const t::Rgba& c, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
    auto l = g.layout(text, s, max_w, 1000.0f, align);
    if (l) dc->DrawTextLayout({x, y}, l.get(), g.brush(c), D2D1_DRAW_TEXT_OPTIONS_NONE);
}

float text_width(Graphics& g, std::wstring_view text, const t::type::Style& s) {
    auto l = g.layout(text, s, 10000.0f);
    DWRITE_TEXT_METRICS m{};
    if (l) l->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

void vertical_scrim(Graphics& g, ID2D1DeviceContext* dc, const RectF& r, bool dark_at_bottom) {
    // The only gradient in the design system: a legibility scrim (docs/DESIGN_SYSTEM.md).
    D2D1_GRADIENT_STOP stops[2] = {{0.0f, D2D1::ColorF(0, 0, 0, 0)}, {1.0f, to_d2d(t::color::scrim_bottom_end)}};
    if (!dark_at_bottom) std::swap(stops[0].color, stops[1].color);
    wil::com_ptr<ID2D1GradientStopCollection> coll;
    dc->CreateGradientStopCollection(stops, 2, coll.put());
    wil::com_ptr<ID2D1LinearGradientBrush> b;
    dc->CreateLinearGradientBrush({{r.x, r.y}, {r.x, r.bottom()}}, coll.get(), b.put());
    if (b) dc->FillRectangle(r.d2d(), b.get());
    (void)g;
}

} // namespace

std::wstring format_time(double seconds, bool force_hours) {
    bool neg = seconds < 0;
    auto s = static_cast<long long>(std::floor(std::abs(seconds)));
    long long h = s / 3600, m = (s / 60) % 60, sec = s % 60;
    std::wstring out = neg ? L"-" : L"";
    if (h > 0 || force_hours) out += std::format(L"{}:{:02}:{:02}", h, m, sec);
    else out += std::format(L"{:02}:{:02}", m, sec);
    return out;
}

std::wstring format_speed(double speed) {
    std::wstring s = std::format(L"{:.2f}", speed);
    while (s.size() > 3 && s.back() == L'0') s.pop_back();  // 1.50 → 1.5, 1.00 → 1.0
    return s + L"\u00D7";
}

Overlay::Overlay(Graphics& g) : g_(g) {
    empty_ = std::make_unique<Layer>(g, kZEmpty);
    top_ = std::make_unique<Layer>(g, kZTop);
    bottom_ = std::make_unique<Layer>(g, kZBottom);
    preview_ = std::make_unique<Layer>(g, kZPreview);
    osd_ = std::make_unique<Layer>(g, kZOsd);
    select_ = std::make_unique<Layer>(g, kZSelect);
    select_->set_visible(false);
    menu_layer_ = std::make_unique<Layer>(g, kZMenu);
    osd_->fade_to(0.0f, 0);
    menu_layer_->set_visible(false);
    preview_->fade_to(0.0f, 0);
}

Overlay::~Overlay() = default;

void Overlay::resize(float w, float h) {
    if (w == w_ && h == h_) return;
    w_ = w;
    h_ = h;
    empty_->set_bounds({0, 0, w, h});
    select_->set_bounds({0, 0, w, h});
    top_->set_bounds({0, 0, w, t::size::top_layer_h});
    const float bh = std::min(t::size::bottom_layer_h, h);
    bottom_->set_bounds({0, h - bh, w, bh});
    osd_->set_bounds({(w - 280) / 2, 72, 280, 96});
    layout();
    draw_empty();
    draw_top();
    draw_bottom();
    if (menu_) close_menu();
}

void Overlay::layout() {
    buttons_.clear();
    // Narrow windows (mini player): keep play, volume, time, More and fullscreen; everything else
    // stays reachable from the More menu and the keyboard.
    compact_ = w_ < 560;
    const float bh = bottom_->bounds().h;
    const float row_y = bh - t::size::control_bar_h + (t::size::control_bar_h - t::size::hit) / 2;
    const float step = t::size::hit + t::size::button_gap;
    float x = t::size::side_pad;
    auto add_left = [&](ButtonId id) {
        buttons_.push_back({id, {x, row_y, t::size::hit, t::size::hit}});
        x += step;
    };
    if (vm_.is_image) {
        if (vm_.has_playlist) {
            add_left(ButtonId::Prev);
            add_left(ButtonId::Next);
        }
        if (!compact_) {
            add_left(ButtonId::ZoomOut);
            add_left(ButtonId::ZoomIn);
            add_left(ButtonId::Fit);
            add_left(ButtonId::Rotate);
        }
        image_text_x_ = x;
    } else {
        add_left(ButtonId::PlayPause);
        if (vm_.has_playlist && !compact_) {
            add_left(ButtonId::Prev);
            add_left(ButtonId::Next);
        }
        add_left(ButtonId::Mute);  // volume slider follows (see volume_rect)
    }

    float rx = w_ - t::size::side_pad - t::size::hit;
    auto add_right = [&](ButtonId id) {
        buttons_.push_back({id, {rx, row_y, t::size::hit, t::size::hit}});
        rx -= step;
    };
    add_right(ButtonId::Fullscreen);
    add_right(ButtonId::More);
    if (vm_.is_image && !compact_) {
        add_right(ButtonId::Info);
        add_right(ButtonId::Capture);
    } else if (!compact_) {
        add_right(ButtonId::Playlist);
        if (vm_.has_multiple_audio) add_right(ButtonId::Audio);
        if (vm_.has_subs) add_right(ButtonId::Subtitles);
        add_right(ButtonId::Capture);
        // Speed is a text button (wider).
        const float sw = 52;
        buttons_.push_back({ButtonId::Speed, {rx + t::size::hit - sw, row_y, sw, t::size::hit}});
    }

    // Top bar: always-on-top pin at the right.
    buttons_.push_back({ButtonId::Pin,
                        {w_ - t::size::side_pad - t::size::hit, (t::size::top_layer_h - t::size::hit) / 2,
                         t::size::hit, t::size::hit},
                        true});
}

void Overlay::set_model(const ViewModel& vm) {
    const bool layout_changed = vm.is_image != vm_.is_image || vm.has_playlist != vm_.has_playlist || vm.has_subs != vm_.has_subs ||
                                vm.has_multiple_audio != vm_.has_multiple_audio;
    const bool top_changed = vm.title != vm_.title || vm.always_on_top != vm_.always_on_top ||
                             vm.has_media != vm_.has_media;
    const bool empty_changed = vm.has_media != vm_.has_media || vm.empty_hint_primary != vm_.empty_hint_primary;
    // Bottom bar redraw only when visible content changes (time at 1 s resolution).
    const bool bottom_changed =
        layout_changed || static_cast<long long>(vm.time) != static_cast<long long>(vm_.time) ||
        vm.duration != vm_.duration || vm.paused != vm_.paused || vm.volume != vm_.volume || vm.mute != vm_.mute ||
        vm.speed != vm_.speed || vm.fullscreen != vm_.fullscreen || vm.has_media != vm_.has_media ||
        vm.ab_a != vm_.ab_a || vm.ab_b != vm_.ab_b || vm.chapter_marks != vm_.chapter_marks ||
        vm.bookmark_marks != vm_.bookmark_marks || vm.mark_in != vm_.mark_in || vm.mark_out != vm_.mark_out ||
        vm.image_info != vm_.image_info || vm.image_fit != vm_.image_fit ||
        std::abs(vm.cache_end - vm_.cache_end) > 1.0 || vm.show_remaining != vm_.show_remaining ||
        (drag_ == Drag::Seek);
    vm_ = vm;
    if (layout_changed) layout();
    if (empty_changed) draw_empty();
    if (top_changed) draw_top();
    if (bottom_changed) draw_bottom();
    g_.commit();
}

void Overlay::set_title_limit(float right_edge) {
    if (right_edge == title_limit_) return;
    title_limit_ = right_edge;
    draw_top();
    g_.commit();
}

void Overlay::show_chrome(bool show) {
    if (show == chrome_shown_) return;
    chrome_shown_ = show;
    const int ms = reduce_motion_ ? 0 : (show ? t::motion::base_ms : t::motion::slow_ms);
    top_->fade_to(show ? 1.0f : 0.0f, ms);
    bottom_->fade_to(show ? 1.0f : 0.0f, ms);
    if (!show) {
        seek_hover_ = false;
        preview_->fade_to(0.0f, 0);
    }
    g_.commit();
}

void Overlay::flash_osd(const std::wstring& text, const std::wstring& caption) {
    osd_text_ = text;
    osd_caption_ = caption;
    osd_until_ = now_ms() + t::motion::osd_hold_ms;
    draw_osd();
    if (!osd_shown_) osd_->fade_to(1.0f, reduce_motion_ ? 0 : t::motion::fast_ms);
    osd_shown_ = true;
    g_.commit();
}

bool Overlay::tick(int64_t now) {
    if (osd_shown_ && now >= osd_until_) {
        osd_shown_ = false;
        osd_->fade_to(0.0f, reduce_motion_ ? 0 : t::motion::slow_ms);
        g_.commit();
    }
    return osd_shown_;
}

RectF Overlay::seek_rect() const {
    const RectF& b = bottom_->bounds();
    const float y = b.y + b.h - t::size::control_bar_h - t::size::seek_hit + 4;
    return {t::size::side_pad, y, std::max(0.0f, w_ - 2 * t::size::side_pad), t::size::seek_hit};
}

RectF Overlay::volume_rect() const {
    for (const auto& b : buttons_)
        if (b.id == ButtonId::Mute) {
            RectF r = to_window(b);
            return {r.right() + 4, r.y, compact_ ? t::size::volume_slider_w * 0.7f : t::size::volume_slider_w, r.h};
        }
    return {};
}

double Overlay::seek_time_at(float x) const {
    const RectF r = seek_rect();
    if (r.w <= 0 || vm_.duration <= 0) return 0;
    return std::clamp((x - r.x) / r.w, 0.0f, 1.0f) * vm_.duration;
}

double Overlay::volume_at(float x) const {
    const RectF r = volume_rect();
    // Slider spans 0..100% linearly; 100..200% boost uses the right fifth (accent-marked).
    const float f = std::clamp((x - r.x) / r.w, 0.0f, 1.0f);
    return f <= 0.8f ? f / 0.8f * 100.0 : 100.0 + (f - 0.8f) / 0.2f * 100.0;
}

RectF Overlay::to_window(const Button& b) const {
    const RectF& base = b.top ? top_->bounds() : bottom_->bounds();
    return {base.x + b.rect.x, base.y + b.rect.y, b.rect.w, b.rect.h};
}

const Overlay::Button* Overlay::button_at(float x, float y) const {
    if (!chrome_shown_ || !vm_.has_media) return nullptr;
    for (const auto& b : buttons_)
        if (to_window(b).contains(x, y)) return &b;
    return nullptr;
}

bool Overlay::hit_chrome(float x, float y) const {
    if (menu_ && menu_rect_.contains(x, y)) return true;
    if (!chrome_shown_ || !vm_.has_media) return false;
    return button_at(x, y) || seek_rect().contains(x, y) || volume_rect().contains(x, y) ||
           bottom_->bounds().contains(x, y) && y > seek_rect().y;
}

Icon Overlay::icon_for(ButtonId id) const {
    switch (id) {
    case ButtonId::PlayPause: return vm_.paused ? Icon::Play : Icon::Pause;
    case ButtonId::Prev: return Icon::Prev;
    case ButtonId::Next: return Icon::Next;
    case ButtonId::Mute:
        return vm_.mute || vm_.volume <= 0 ? Icon::Mute : vm_.volume < 50 ? Icon::VolumeLow : Icon::Volume;
    case ButtonId::Subtitles: return Icon::Subtitles;
    case ButtonId::Audio: return Icon::AudioTrack;
    case ButtonId::Playlist: return Icon::Playlist;
    case ButtonId::More: return Icon::More;
    case ButtonId::Fullscreen: return vm_.fullscreen ? Icon::ExitFullscreen : Icon::Fullscreen;
    case ButtonId::Pin: return Icon::Pin;
    case ButtonId::Open: return Icon::Folder;
    case ButtonId::Capture: return Icon::TextScan;
    case ButtonId::ZoomIn: return Icon::ZoomIn;
    case ButtonId::ZoomOut: return Icon::ZoomOut;
    case ButtonId::Fit: return Icon::Fit;
    case ButtonId::Rotate: return Icon::Rotate;
    case ButtonId::Info: return Icon::Info;
    default: return Icon::More;
    }
}

void Overlay::draw_top() {
    top_->set_visible(vm_.has_media);
    if (!vm_.has_media) return;
    top_->draw([&](ID2D1DeviceContext* dc) {
        const RectF r{0, 0, w_, t::size::top_layer_h};
        vertical_scrim(g_, dc, r, false);
        const float right = title_limit_ > 0 ? title_limit_ - t::space::s4 : w_ - t::size::side_pad - t::size::hit - t::space::s4;
        const float max_w = std::max(0.0f, right - t::size::side_pad);
        draw_text(g_, dc, vm_.title, t::type::title, t::size::side_pad, 16, max_w, t::color::text);
        for (const auto& b : buttons_) {
            if (!b.top) continue;
            const bool hot = hover_ == b.id;
            if (hot) fill_round(g_, dc, b.rect, t::radius::md, t::color::line);
            const float pad = (b.rect.w - t::size::icon) / 2;
            draw_icon(g_, dc, Icon::Pin, b.rect.x + pad, b.rect.y + pad, t::size::icon,
                      vm_.always_on_top ? t::color::accent : hot ? t::color::text : t::color::text_muted);
        }
    });
}

void Overlay::draw_bottom() {
    bottom_->set_visible(vm_.has_media);
    if (!vm_.has_media) return;
    const RectF lb = bottom_->bounds();
    bottom_->draw([&](ID2D1DeviceContext* dc) {
        vertical_scrim(g_, dc, {0, 0, lb.w, lb.h}, true);

        if (!vm_.is_image) draw_seek_bar(dc);

        // Buttons.
        for (const auto& b : buttons_) {
            if (b.top) continue;
            const bool hot = hover_ == b.id;
            if (hot) fill_round(g_, dc, b.rect, t::radius::md, t::color::line);
            if (b.id == ButtonId::Speed) {
                const bool non_default = std::abs(vm_.speed - 1.0) > 1e-3;
                draw_text(g_, dc, format_speed(vm_.speed), t::type::time, b.rect.x, b.rect.y + 7, b.rect.w,
                          non_default ? t::color::accent : hot ? t::color::text : t::color::text_muted,
                          DWRITE_TEXT_ALIGNMENT_CENTER);
                continue;
            }
            const float pad = (b.rect.w - t::size::icon) / 2;
            const bool primary = b.id == ButtonId::PlayPause;
            const bool active = b.id == ButtonId::Fit && vm_.image_fit;
            draw_icon(g_, dc, icon_for(b.id), b.rect.x + pad, b.rect.y + pad, t::size::icon,
                      active ? t::color::accent : primary || hot ? t::color::text : t::color::text_muted);
        }
        if (vm_.is_image) {
            const float y = lb.h - t::size::control_bar_h + (t::size::control_bar_h - t::size::hit) / 2 + 7;
            const float right = compact_ ? 2.0f : 4.0f;  // buttons on the right
            const float max_w = w_ - image_text_x_ - right * (t::size::hit + t::size::button_gap) - t::size::side_pad;
            draw_text(g_, dc, vm_.image_info, t::type::time, image_text_x_ + t::space::s1, y, std::max(0.0f, max_w),
                      t::color::text_muted);
            return;
        }
        draw_volume_and_time(dc);
    });
}

void Overlay::draw_seek_bar(ID2D1DeviceContext* dc) {
    const RectF lb = bottom_->bounds();
    {
        RectF sr = seek_rect();  // local coordinates
        sr.y -= lb.y;
        const bool grow = seek_hover_ || drag_ == Drag::Seek;
        const float th = grow ? t::size::seek_track_hover : t::size::seek_track;
        const float cy = sr.y + sr.h / 2;
        const RectF track{sr.x, cy - th / 2, sr.w, th};
        fill_round(g_, dc, track, th / 2, t::color::line_strong);
        auto x_of = [&](double sec) {
            return vm_.duration > 0 ? sr.x + static_cast<float>(std::clamp(sec / vm_.duration, 0.0, 1.0)) * sr.w
                                    : sr.x;
        };
        if (vm_.cache_end > vm_.time && vm_.duration > 0) {
            const float x0 = x_of(vm_.time), x1 = x_of(vm_.cache_end);
            fill_round(g_, dc, {x0, track.y, x1 - x0, th}, th / 2, t::color::seek_buffered);
        }
        if (vm_.mark_in || vm_.mark_out) {
            const float x0 = x_of(vm_.mark_in.value_or(0)), x1 = x_of(vm_.mark_out.value_or(vm_.duration));
            dc->FillRectangle(D2D1::RectF(x0, track.y - 3, x1, track.y + th + 3), g_.brush(t::color::line));
        }
        const float px = x_of(drag_ == Drag::Seek ? seek_time_at(seek_hover_x_) : vm_.time);
        fill_round(g_, dc, {sr.x, track.y, px - sr.x, th}, th / 2, t::color::accent);
        if (vm_.ab_a) {
            const float x0 = x_of(*vm_.ab_a), x1 = vm_.ab_b ? x_of(*vm_.ab_b) : x0 + 2;
            dc->FillRectangle(D2D1::RectF(x0, track.y + th + 2, x1, track.y + th + 4), g_.brush(t::color::accent));
        }
        for (double c : vm_.chapter_marks) {
            const float x = x_of(c);
            dc->FillRectangle(D2D1::RectF(x - 0.75f, track.y, x + 0.75f, track.y + th), g_.brush(t::color::bg));
        }
        for (double b : vm_.bookmark_marks) {
            const float x = x_of(b);
            dc->FillEllipse(D2D1::Ellipse({x, track.y - 5}, 2, 2), g_.brush(t::color::text));
        }
        if (grow) {
            const float r = t::size::seek_thumb / 2;
            dc->FillEllipse(D2D1::Ellipse({px, cy}, r, r), g_.brush(t::color::text));
        }
    }
}

void Overlay::draw_volume_and_time(ID2D1DeviceContext* dc) {
    const RectF lb = bottom_->bounds();
    {
        // Volume slider next to the mute button.
        RectF vr = volume_rect();
        vr.y -= lb.y;
        const float vy = vr.y + vr.h / 2;
        fill_round(g_, dc, {vr.x, vy - 1.5f, vr.w, 3}, 1.5f, t::color::line_strong);
        const double vol = vm_.mute ? 0.0 : vm_.volume;
        const float f = static_cast<float>(vol <= 100 ? vol / 100 * 0.8 : 0.8 + (vol - 100) / 100 * 0.2);
        fill_round(g_, dc, {vr.x, vy - 1.5f, vr.w * f, 3}, 1.5f, vol > 100 ? t::color::accent : t::color::text);
        dc->FillRectangle(D2D1::RectF(vr.x + vr.w * 0.8f - 0.5f, vy - 4, vr.x + vr.w * 0.8f + 0.5f, vy + 4),
                          g_.brush(t::color::text_faint));  // 100% tick

        // Time readout after the slider (tabular figures).
        const double shown = vm_.show_remaining ? vm_.time - vm_.duration : vm_.time;
        const bool hours = vm_.duration >= 3600;
        std::wstring time_text = format_time(shown, hours);
        if (vm_.duration > 0) time_text += L"  /  " + format_time(vm_.duration, hours);
        draw_text(g_, dc, time_text, t::type::time, vr.right() + t::space::s4, vr.y + 7, 220, t::color::text_muted);
    }
}

void Overlay::draw_osd() {
    osd_->draw([&](ID2D1DeviceContext* dc) {
        const RectF b = osd_->bounds();
        const float tw = text_width(g_, osd_text_, t::type::display);
        const float cw = osd_caption_.empty() ? 0 : text_width(g_, osd_caption_, t::type::caption);
        const float w = std::min(b.w, std::max(tw, cw) + 2 * t::space::s5);
        const float h = osd_caption_.empty() ? 56.0f : 76.0f;
        const RectF card{(b.w - w) / 2, 0, w, h};
        fill_round(g_, dc, card, t::radius::lg, t::color::overlay_scrim);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(card.d2d(), t::radius::lg, t::radius::lg),
                                 g_.brush(t::color::line), 1.0f);
        draw_text(g_, dc, osd_text_, t::type::display, card.x, card.y + 8, card.w, t::color::text,
                  DWRITE_TEXT_ALIGNMENT_CENTER);
        if (!osd_caption_.empty())
            draw_text(g_, dc, osd_caption_, t::type::caption, card.x, card.y + 50, card.w, t::color::text_muted,
                      DWRITE_TEXT_ALIGNMENT_CENTER);
    });
}

void Overlay::draw_empty() {
    empty_->set_visible(!vm_.has_media);
    if (vm_.has_media) return;
    empty_->draw([&](ID2D1DeviceContext* dc) {
        const float cx = w_ / 2, cy = h_ / 2;
        constexpr float icon = t::size::app_icon_large;
        if (cy > icon + 72) g_.draw_app_icon(dc, cx - icon / 2, cy - icon - t::space::s6, icon);
        draw_text(g_, dc, vm_.empty_hint_primary, t::type::title, 0, cy - 16, w_, t::color::text,
                  DWRITE_TEXT_ALIGNMENT_CENTER);
        draw_text(g_, dc, vm_.empty_hint_secondary, t::type::body, 0, cy + 12, w_, t::color::text_muted,
                  DWRITE_TEXT_ALIGNMENT_CENTER);
    });
}

void Overlay::open_menu(const Menu& menu, const RectF& anchor) {
    menu_ = menu;
    menu_hover_ = -1;
    const float title_h = menu.title.empty() ? 0.0f : 32.0f;
    float h = t::space::s2 * 2 + title_h;
    for (const auto& it : menu.items) h += t::size::row_h + (it.separator_before ? 9.0f : 0.0f);
    menu_content_h_ = h;
    menu_scroll_ = 0;
    h = std::min(h, h_ - 2 * t::space::s4);
    // Start with the checked item in view (long speed or playlist menus).
    if (menu_content_h_ > h) {
        float cy = t::space::s2 + title_h;
        for (const auto& it : menu.items) {
            if (it.separator_before) cy += 9.0f;
            if (it.checked && cy + t::size::row_h > h && menu.id != 0) {
                menu_scroll_ = std::min(menu_content_h_ - h, cy - h / 2);
                break;
            }
            cy += t::size::row_h;
        }
    }
    const float w = std::min(menu.width > 0 ? menu.width : t::size::popover_w, w_ - 2 * t::space::s2);
    float x = std::clamp(anchor.x + anchor.w / 2 - w / 2, t::space::s2, std::max(t::space::s2, w_ - w - t::space::s2));
    float y = anchor.y - h - t::space::s2;
    if (y < t::space::s2) y = anchor.bottom() + t::space::s2;
    y = std::clamp(y, t::space::s2, std::max(t::space::s2, h_ - h - t::space::s2));  // always fully on screen
    menu_rect_ = {x, y, w, h};
    // Layer includes room for the soft shadow.
    const float m = t::shadow::popover_blur;
    menu_layer_->set_bounds({x - m, y - m, w + 2 * m, h + 2 * m});
    menu_layer_->set_visible(true);
    draw_menu();
    menu_layer_->fade_to(0.0f, 0);
    menu_layer_->fade_to(1.0f, reduce_motion_ ? 0 : t::motion::fast_ms);
    g_.commit();
}

void Overlay::close_menu() {
    if (!menu_) return;
    menu_.reset();
    menu_layer_->set_visible(false);
    g_.commit();
}

int Overlay::menu_row_at(float x, float y) const {
    if (!menu_ || !menu_rect_.contains(x, y)) return -1;
    float ry = menu_rect_.y - menu_scroll_ + t::space::s2 + (menu_->title.empty() ? 0.0f : 32.0f);
    for (size_t i = 0; i < menu_->items.size(); ++i) {
        if (menu_->items[i].separator_before) ry += 9.0f;
        if (y >= ry && y < ry + t::size::row_h) return static_cast<int>(i);
        ry += t::size::row_h;
    }
    return -1;
}

bool Overlay::menu_wheel(float delta) {
    if (!menu_) return false;
    const float max_scroll = std::max(0.0f, menu_content_h_ - menu_rect_.h);
    const float ns = std::clamp(menu_scroll_ - delta / 120.0f * 72.0f, 0.0f, max_scroll);
    if (ns != menu_scroll_) {
        menu_scroll_ = ns;
        menu_hover_ = -1;
        draw_menu();
        g_.commit();
    }
    return true;
}

void Overlay::draw_menu() {
    if (!menu_) return;
    menu_layer_->draw([&](ID2D1DeviceContext* dc) {
        const float m = t::shadow::popover_blur;
        const RectF card{m, m, menu_rect_.w, menu_rect_.h};
        // Soft shadow: a few stacked translucent rounded rects (cheap, static, drawn once).
        for (int i = 4; i >= 1; --i) {
            const float grow = static_cast<float>(i) * 4.0f;
            RectF s{card.x - grow / 2, card.y + t::shadow::popover_y - grow / 2 + 2, card.w + grow, card.h + grow};
            fill_round(g_, dc, s, t::radius::lg + grow / 2, t::hex(0x000000, t::shadow::popover_alpha / 6));
        }
        fill_round(g_, dc, card, t::radius::lg, t::color::surface);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(card.d2d(), t::radius::lg, t::radius::lg),
                                 g_.brush(t::color::line), 1.0f);
        dc->PushAxisAlignedClip(D2D1::RectF(card.x, card.y + 4, card.right(), card.bottom() - 4),
                                D2D1_ANTIALIAS_MODE_ALIASED);
        float y = card.y + t::space::s2 - menu_scroll_;
        if (!menu_->title.empty()) {
            draw_text(g_, dc, menu_->title, t::type::caption, card.x + t::space::s4, y + 8, card.w - 32,
                      t::color::text_faint);
            y += 32.0f;
        }
        for (size_t i = 0; i < menu_->items.size(); ++i) {
            const auto& it = menu_->items[i];
            if (it.separator_before) {
                dc->FillRectangle(D2D1::RectF(card.x + 12, y + 4, card.right() - 12, y + 5), g_.brush(t::color::line));
                y += 9.0f;
            }
            const RectF row{card.x + 4, y, card.w - 8, t::size::row_h};
            if (static_cast<int>(i) == menu_hover_ && it.enabled && !it.info)
                fill_round(g_, dc, row, t::radius::md, t::color::surface_raised);
            if (it.checked)
                draw_icon(g_, dc, Icon::Check, row.x + 8, row.y + 8, t::size::icon, t::color::accent);
            const auto& c = it.info ? t::color::text : !it.enabled ? t::color::text_faint : t::color::text;
            const float detail_w = it.detail.empty() ? 0.0f : menu_->detail_w;
            const float lx = it.info ? row.x + 12 : row.x + 36;
            draw_text(g_, dc, it.label, it.checked ? t::type::body_strong : t::type::body, lx, row.y + 9,
                      row.right() - 8 - detail_w - lx, c);
            if (!it.detail.empty())
                draw_text(g_, dc, it.detail, t::type::caption, row.right() - 8 - detail_w, row.y + 10, detail_w,
                          t::color::text_faint, DWRITE_TEXT_ALIGNMENT_TRAILING);
            y += t::size::row_h;
        }
        dc->PopAxisAlignedClip();
        if (menu_content_h_ > card.h) {  // slim scroll indicator
            const float track = card.h - 16, bar = std::max(24.0f, track * card.h / menu_content_h_);
            const float at = card.y + 8 + (track - bar) * menu_scroll_ / (menu_content_h_ - card.h);
            fill_round(g_, dc, {card.right() - 6, at, 3, bar}, 1.5f, t::color::line_strong);
        }
    });
}

void Overlay::set_preview_image(const uint8_t* bgra, int w, int h, int stride) {
    preview_bmp_.reset();
    if (bgra && w > 0 && h > 0) {
        D2D1_BITMAP_PROPERTIES1 p = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        g_.dc()->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(h)}, bgra, stride, p, preview_bmp_.put());
        preview_w_ = w;
        preview_h_ = h;
    }
    draw_preview();
    g_.commit();
}

void Overlay::draw_preview() {
    if (!seek_hover_ || vm_.duration <= 0) {
        preview_->fade_to(0.0f, 0);
        return;
    }
    const RectF sr = seek_rect();
    const float pw = t::size::preview_w;
    const float ph = preview_bmp_ && preview_w_ > 0 ? pw * preview_h_ / preview_w_ : 0.0f;
    const float total_h = ph + 28;
    const float x = std::clamp(seek_hover_x_ - pw / 2, t::space::s2, std::max(t::space::s2, w_ - pw - t::space::s2));
    preview_->set_bounds({x, sr.y - total_h - t::space::s2, pw, total_h});
    const double sec = seek_time_at(seek_hover_x_);
    preview_->draw([&](ID2D1DeviceContext* dc) {
        if (preview_bmp_ && ph > 0) {
            dc->DrawBitmap(preview_bmp_.get(), D2D1::RectF(0, 0, pw, ph), 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
            dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, pw - 0.5f, ph - 0.5f), t::radius::sm,
                                                       t::radius::sm),
                                     g_.brush(t::color::line), 1.0f);
        }
        const std::wstring label = format_time(sec, vm_.duration >= 3600);
        const float lw = text_width(g_, label, t::type::time) + 16;
        const RectF chip{(pw - lw) / 2, ph + 4, lw, 22};
        fill_round(g_, dc, chip, t::radius::sm, t::color::overlay_scrim);
        draw_text(g_, dc, label, t::type::time, chip.x, chip.y + 3, chip.w, t::color::text,
                  DWRITE_TEXT_ALIGNMENT_CENTER);
    });
    preview_->fade_to(1.0f, 0);
}

UiEvent Overlay::pointer_move(float x, float y) {
    UiEvent ev;
    if (selecting_) {
        if (select_drag_) {
            sel_x1_ = std::clamp(x, select_area_.x, select_area_.right());
            sel_y1_ = std::clamp(y, select_area_.y, select_area_.bottom());
            draw_select();
            g_.commit();
        }
        return ev;
    }
    if (menu_) {
        int row = menu_row_at(x, y);
        if (row != menu_hover_) {
            menu_hover_ = row;
            draw_menu();
            g_.commit();
        }
        return ev;
    }
    if (drag_ == Drag::Seek) {
        seek_hover_x_ = x;
        draw_bottom();
        draw_preview();
        g_.commit();
        return {UiEvent::Kind::SeekTo, ButtonId::None, seek_time_at(x)};
    }
    if (drag_ == Drag::Volume) return {UiEvent::Kind::Volume, ButtonId::None, volume_at(x)};

    const Button* b = button_at(x, y);
    const ButtonId hov = b ? b->id : ButtonId::None;
    const bool over_seek = chrome_shown_ && vm_.has_media && vm_.duration > 0 && seek_rect().contains(x, y);
    bool redraw_bottom = false, redraw_top = false;
    if (hov != hover_) {
        const bool was_top = hover_ == ButtonId::Pin, now_top = hov == ButtonId::Pin;
        hover_ = hov;
        redraw_top = was_top || now_top;
        redraw_bottom = !was_top || !now_top;
    }
    if (over_seek != seek_hover_) {
        seek_hover_ = over_seek;
        redraw_bottom = true;
        if (!over_seek) ev.kind = UiEvent::Kind::SeekPreviewEnd;
    }
    if (over_seek) {
        seek_hover_x_ = x;
        draw_preview();
        ev = {UiEvent::Kind::SeekPreview, ButtonId::None, seek_time_at(x)};
    } else {
        draw_preview();
    }
    if (redraw_bottom) draw_bottom();
    if (redraw_top) draw_top();
    g_.commit();
    return ev;
}

UiEvent Overlay::pointer_down(float x, float y) {
    if (selecting_) {
        if (!select_area_.contains(x, y)) {
            selecting_ = false;
            select_->set_visible(false);
            g_.commit();
            return {UiEvent::Kind::RegionCancelled};
        }
        select_drag_ = true;
        sel_x0_ = sel_x1_ = x;
        sel_y0_ = sel_y1_ = y;
        draw_select();
        g_.commit();
        return {};
    }
    if (menu_) {
        int row = menu_row_at(x, y);
        if (row < 0) {
            int id = menu_->id;
            close_menu();
            return {UiEvent::Kind::MenuDismiss, ButtonId::None, 0, id};
        }
        return {};
    }
    if (!chrome_shown_ || !vm_.has_media) return {};
    if (vm_.duration > 0 && seek_rect().contains(x, y)) {
        drag_ = Drag::Seek;
        seek_hover_x_ = x;
        seek_hover_ = true;
        draw_bottom();
        g_.commit();
        return {UiEvent::Kind::SeekTo, ButtonId::None, seek_time_at(x)};
    }
    if (volume_rect().contains(x, y)) {
        drag_ = Drag::Volume;
        return {UiEvent::Kind::Volume, ButtonId::None, volume_at(x)};
    }
    if (const Button* b = button_at(x, y)) pressed_ = b->id;
    return {};
}

UiEvent Overlay::pointer_up(float x, float y) {
    if (selecting_ && select_drag_) {
        select_drag_ = false;
        RectF r{std::min(sel_x0_, sel_x1_), std::min(sel_y0_, sel_y1_), std::abs(sel_x1_ - sel_x0_),
                std::abs(sel_y1_ - sel_y0_)};
        if (r.w < 6 || r.h < 6) return {};  // a click, not a drag: keep selecting
        selecting_ = false;
        select_->set_visible(false);
        g_.commit();
        UiEvent ev{UiEvent::Kind::RegionSelected};
        ev.anchor = r;
        return ev;
    }
    if (menu_) {
        int row = menu_row_at(x, y);
        if (row >= 0 && menu_->items[static_cast<size_t>(row)].enabled && !menu_->items[static_cast<size_t>(row)].info) {
            UiEvent ev{UiEvent::Kind::MenuPick, ButtonId::None, 0, menu_->id,
                       menu_->items[static_cast<size_t>(row)].tag};
            close_menu();
            return ev;
        }
        return {};
    }
    if (drag_ != Drag::None) {
        const Drag d = drag_;
        drag_ = Drag::None;
        seek_hover_ = seek_rect().contains(x, y);
        draw_bottom();
        g_.commit();
        if (d == Drag::Seek) {
            UiEvent ev{UiEvent::Kind::SeekTo, ButtonId::None, seek_time_at(x)};
            ev.final = true;
            return ev;
        }
        return {};
    }
    const Button* b = button_at(x, y);
    const ButtonId was = pressed_;
    pressed_ = ButtonId::None;
    if (b && b->id == was) return {UiEvent::Kind::Button, b->id, 0, 0, 0, to_window(*b)};
    return {};
}

void Overlay::begin_region_select(const RectF& area, const std::wstring& hint) {
    close_menu();
    selecting_ = true;
    select_drag_ = false;
    select_area_ = area;
    select_hint_ = hint;
    sel_x0_ = sel_x1_ = sel_y0_ = sel_y1_ = 0;
    select_->set_visible(true);
    select_->fade_to(1.0f, 0);
    draw_select();
    g_.commit();
}

UiEvent Overlay::region_key(unsigned vk) {
    if (!selecting_) return {};
    if (vk == VK_RETURN) {
        selecting_ = false;
        select_->set_visible(false);
        g_.commit();
        UiEvent ev{UiEvent::Kind::RegionSelected};
        ev.anchor = select_area_;
        return ev;
    }
    if (vk == VK_ESCAPE) {
        selecting_ = false;
        select_->set_visible(false);
        g_.commit();
        return {UiEvent::Kind::RegionCancelled};
    }
    return {};
}

void Overlay::draw_select() {
    select_->draw([&](ID2D1DeviceContext* dc) {
        const RectF sel{std::min(sel_x0_, sel_x1_), std::min(sel_y0_, sel_y1_), std::abs(sel_x1_ - sel_x0_),
                        std::abs(sel_y1_ - sel_y0_)};
        const bool has = sel.w > 0 && sel.h > 0;
        auto* dim = g_.brush(t::hex(0x000000, 0.45f));
        if (!has) {
            dc->FillRectangle(D2D1::RectF(0, 0, w_, h_), dim);
        } else {  // dim everything except the selection
            dc->FillRectangle(D2D1::RectF(0, 0, w_, sel.y), dim);
            dc->FillRectangle(D2D1::RectF(0, sel.bottom(), w_, h_), dim);
            dc->FillRectangle(D2D1::RectF(0, sel.y, sel.x, sel.bottom()), dim);
            dc->FillRectangle(D2D1::RectF(sel.right(), sel.y, w_, sel.bottom()), dim);
            dc->DrawRectangle(sel.d2d(), g_.brush(t::color::accent), t::size::focus_ring);
        }
        const float tw = text_width(g_, select_hint_, t::type::body) + 2 * t::space::s4;
        const RectF chip{(w_ - tw) / 2, t::space::s5, tw, 36};
        fill_round(g_, dc, chip, t::radius::md, t::color::overlay_scrim);
        draw_text(g_, dc, select_hint_, t::type::body, chip.x, chip.y + 9, chip.w, t::color::text,
                  DWRITE_TEXT_ALIGNMENT_CENTER);
    });
}

void Overlay::pointer_leave() {
    if (drag_ != Drag::None) return;
    bool changed = hover_ != ButtonId::None || seek_hover_;
    hover_ = ButtonId::None;
    seek_hover_ = false;
    if (changed) {
        draw_bottom();
        draw_top();
        draw_preview();
        g_.commit();
    }
}

UiEvent Overlay::wheel_over_volume(float x, float y, float delta) {
    if (!chrome_shown_ || !volume_rect().contains(x, y)) return {};
    const double v = std::clamp((vm_.mute ? 0.0 : vm_.volume) + (delta > 0 ? 5.0 : -5.0), 0.0, 200.0);
    return {UiEvent::Kind::Volume, ButtonId::None, v};
}

} // namespace dvexo::ui
