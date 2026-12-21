// Settings page of SectionsView: a searchable list of grouped rows. The app builds the rows
// (labels, values, what is enabled) and receives clicks; this file only lays them out.
#include "ui/sections.h"

#include <algorithm>
#include <cmath>

namespace dvexo::ui {
namespace t = tokens;

namespace {

float line_h(const t::type::Style& s) { return s.size * t::type::line_height; }

void round_rect(Graphics& g, ID2D1DeviceContext* dc, const RectF& r, float radius, const t::Rgba& c) {
    dc->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), g.brush(c));
}

} // namespace

void SectionsView::set_settings(const SettingsVm& vm) {
    settings_ = vm;
    if (section_ == Section::Settings) {
        draw_page();
        g_.commit();
    }
}

void SectionsView::draw_settings(ID2D1DeviceContext* dc) {
    RectF c = content_rect();
    const float cw = std::min(c.w, t::size::settings_max_w);
    c = {std::round(c.x + (c.w - cw) / 2), c.y, cw, c.h};
    float& scroll = scroll_[static_cast<int>(Section::Settings)];
    float y = c.y + t::space::s5 - scroll;
    const float top = y;

    // Header with the search field.
    const float search_w = std::min(260.0f, c.w * 0.45f);
    text(dc, L"Settings", t::type::headline, c.x, y, c.w - search_w - t::space::s4, t::color::text);
    const RectF sr{c.right() - search_w, y, search_w, t::size::button_h};
    const bool empty = settings_.query.empty();
    round_rect(g_, dc, sr, t::radius::sm, t::color::surface);
    dc->DrawRoundedRectangle(
        D2D1::RoundedRect({sr.x + 0.5f, sr.y + 0.5f, sr.right() - 0.5f, sr.bottom() - 0.5f}, t::radius::sm, t::radius::sm),
        g_.brush(empty ? t::color::line : t::color::accent_line), 1.0f);
    draw_icon(g_, dc, Icon::Search, sr.x + 8, sr.y + 8, 16, t::color::text_muted);
    text(dc, empty ? std::wstring_view(L"Type to search") : std::wstring_view(settings_.query), t::type::body,
         sr.x + 32, sr.y + (sr.h - line_h(t::type::body)) / 2, sr.w - 66, empty ? t::color::text_faint : t::color::text);
    if (!empty) icon_button(dc, {sr.right() - 32, sr.y, 32, 32}, Icon::Close, sid::SetSearchClear, 0);
    y += t::size::button_h + t::space::s2;

    if (settings_.rows.empty())
        text(dc, L"No setting matches \u201C" + settings_.query + L"\u201D", t::type::body, c.x, y + t::space::s4, c.w,
             t::color::text_muted);

    for (const auto& r : settings_.rows) {
        if (r.type == SettingRow::Type::Header) {
            y += t::space::s5;
            text(dc, r.label, {11.5f, 600, 1.0f, false}, c.x, y, c.w, t::color::text_faint);
            y += t::space::s5;
            continue;
        }
        const float rh = r.desc.empty() ? 44.0f : 60.0f;
        const RectF row{c.x, y, c.w, rh};
        y += rh;
        if (row.bottom() < t::size::nav_h || row.y > h_) continue;
        dc->FillRectangle(D2D1::RectF(row.x, row.bottom() - 1, row.right(), row.bottom()), g_.brush(t::color::line));

        // Control on the right; its width decides how much room the label gets.
        const float cy = row.y + (rh - t::size::button_h) / 2;
        const t::Rgba fg = r.enabled ? t::color::text : t::color::text_faint;
        float used = 0;
        switch (r.type) {
        case SettingRow::Type::Toggle: {
            const float tw = 40, th = 22;
            const RectF tr{row.right() - tw, row.y + (rh - th) / 2, tw, th};
            const bool hover = hover_id_ == sid::SetToggle && hover_tag_ == r.id && !hover_nav_;
            const t::Rgba fill = r.on ? (hover ? t::color::accent_hover : t::color::accent)
                                      : (hover ? t::color::line_strong : t::color::surface_raised);
            round_rect(g_, dc, tr, th / 2, fill);
            const float kx = r.on ? tr.right() - th / 2 : tr.x + th / 2;
            dc->FillEllipse(D2D1::Ellipse({kx, tr.y + th / 2}, 7, 7),
                            g_.brush(r.on ? t::color::accent_on : t::color::text_muted));
            used = tw;
            hits_.push_back({row, sid::SetToggle, r.id, r.enabled});  // the whole row toggles
            break;
        }
        case SettingRow::Type::Stepper: {
            const float vw = 72;
            const float x0 = row.right() - 2 * t::size::button_h - vw;
            icon_button(dc, {x0, cy, 32, 32}, Icon::Minimize, sid::SetStepDown, r.id, false, r.enabled && r.can_down);
            text(dc, r.value, t::type::time, x0 + 32, cy + (32 - line_h(t::type::time)) / 2, vw, fg, 1,
                 DWRITE_TEXT_ALIGNMENT_CENTER);
            icon_button(dc, {x0 + 32 + vw, cy, 32, 32}, Icon::Plus, sid::SetStepUp, r.id, false, r.enabled && r.can_up);
            used = 2 * t::size::button_h + vw;
            break;
        }
        case SettingRow::Type::Choice: {
            for (const auto& o : r.options) used += button_width(o, false);
            float x = row.right() - used;
            round_rect(g_, dc, {x, cy, used, t::size::button_h}, t::radius::sm, t::color::surface);
            for (size_t i = 0; i < r.options.size(); ++i) {
                const float bw = button_width(r.options[i], false);
                const RectF br{x, cy, bw, t::size::button_h};
                const int64_t tag = pack_item(r.id, static_cast<int>(i));
                const bool sel = static_cast<int>(i) == r.selected;
                const bool hover = hover_id_ == sid::SetChoice && hover_tag_ == tag && !hover_nav_;
                if (sel) round_rect(g_, dc, br, t::radius::sm, t::color::surface_raised);
                text(dc, r.options[i], t::type::label, x, cy + (32 - line_h(t::type::label)) / 2, bw,
                     sel ? t::color::accent : hover ? t::color::text : t::color::text_muted, 1,
                     DWRITE_TEXT_ALIGNMENT_CENTER);
                hits_.push_back({br, sid::SetChoice, tag, r.enabled});
                x += bw;
            }
            break;
        }
        case SettingRow::Type::Button:
            used = button_width(r.value, false);
            button(dc, row.right() - used, cy, r.value, sid::SetButton, r.id, r.on ? 2 /*destructive*/ : 1 /*secondary*/,
                   r.enabled);
            break;
        case SettingRow::Type::Info:
            used = std::min(text_w(r.value, t::type::meta), row.w * 0.6f);
            text(dc, r.value, t::type::meta, row.right() - used, row.y + (rh - line_h(t::type::meta)) / 2, used + 1,
                 t::color::text_muted, 1, DWRITE_TEXT_ALIGNMENT_TRAILING);
            break;
        case SettingRow::Type::Header: break;
        }
        const float lw = row.w - used - t::space::s4;
        if (r.desc.empty()) {
            text(dc, r.label, t::type::body, row.x, row.y + (rh - line_h(t::type::body)) / 2, lw, fg);
        } else {
            text(dc, r.label, t::type::body, row.x, row.y + 9, lw, fg);
            text(dc, r.desc, t::type::caption, row.x, row.y + 31, lw, t::color::text_muted);
        }
    }
    content_h_ = y - top + t::space::s6;  // y and top both include the scroll offset
    const float max_scroll = std::max(0.0f, content_h_ - (h_ - t::size::nav_h) + t::space::s5);
    if (scroll > max_scroll) scroll = max_scroll;
}

} // namespace dvexo::ui
