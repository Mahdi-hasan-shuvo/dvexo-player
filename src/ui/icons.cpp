#include "ui/icons.h"

#include <array>
#include <cctype>
#include <cstdlib>

namespace dvexo::ui {
namespace {

// 24x24 grid, stroke 1.5, round caps/joins. Keep in sync with src/ui/assets/icons/*.svg.
constexpr std::array<const char*, static_cast<size_t>(Icon::Count)> kPaths = {
    /* Play */ "M8 5.5 L18.5 12 L8 18.5 Z",
    /* Pause */ "M8.5 5.5 V18.5 M15.5 5.5 V18.5",
    /* Next */ "M6 6 L15 12 L6 18 Z M18 6 V18",
    /* Prev */ "M18 6 L9 12 L18 18 Z M6 6 V18",
    /* Volume */ "M4 9.5 H7.5 L12 5.5 V18.5 L7.5 14.5 H4 Z M15.5 9 A4 4 0 0 1 15.5 15 M18 6.5 A8 8 0 0 1 18 17.5",
    /* VolumeLow */ "M4 9.5 H7.5 L12 5.5 V18.5 L7.5 14.5 H4 Z M15.5 9 A4 4 0 0 1 15.5 15",
    /* Mute */ "M4 9.5 H7.5 L12 5.5 V18.5 L7.5 14.5 H4 Z M16 9.5 L21 14.5 M21 9.5 L16 14.5",
    /* Fullscreen */ "M4 9 V4 H9 M15 4 H20 V9 M20 15 V20 H15 M9 20 H4 V15",
    /* ExitFullscreen */ "M9 4 V9 H4 M20 9 H15 V4 M15 20 V15 H20 M4 15 H9 V20",
    /* Subtitles */ "M3.5 6 H20.5 V18 H3.5 Z M7 14.5 H11 M13.5 14.5 H17 M7 11 H17",
    /* AudioTrack */ "M5 10 V14 M9 7 V17 M13 4.5 V19.5 M17 8 V16 M21 11 V13",
    /* Playlist */ "M4 6.5 H16 M4 12 H16 M4 17.5 H11 M15 15 L20 17.5 L15 20 Z",
    /* Sliders */ "M4 7 H20 M4 17 H20 M14 4.5 V9.5 M9 14.5 V19.5",
    /* More */ "M5 12 A1 1 0 1 0 7 12 A1 1 0 1 0 5 12 M11 12 A1 1 0 1 0 13 12 A1 1 0 1 0 11 12 "
               "M17 12 A1 1 0 1 0 19 12 A1 1 0 1 0 17 12",
    /* Pin */ "M9 4 H15 M10 4 V10 L7 14 H17 L14 10 V4 M12 14 V20",
    /* Close */ "M6 6 L18 18 M18 6 L6 18",
    /* Folder */ "M3.5 6.5 A1 1 0 0 1 4.5 5.5 H9.5 L11.5 7.5 H19.5 A1 1 0 0 1 20.5 8.5 V17.5 A1 1 0 0 1 19.5 18.5 "
                 "H4.5 A1 1 0 0 1 3.5 17.5 Z",
    /* Repeat */ "M17 3.5 L20 6.5 L17 9.5 M4 11.5 V10.5 A4 4 0 0 1 8 6.5 H20 M7 20.5 L4 17.5 L7 14.5 "
                 "M20 12.5 V13.5 A4 4 0 0 1 16 17.5 H4",
    /* RepeatOne */ "M17 3.5 L20 6.5 L17 9.5 M4 11.5 V10.5 A4 4 0 0 1 8 6.5 H20 M7 20.5 L4 17.5 L7 14.5 "
                    "M20 12.5 V13.5 A4 4 0 0 1 16 17.5 H4 M11.25 10.75 L12.5 10 V14.5",
    /* Shuffle */ "M4 7 H7 L17 17 H20 M17 14 L20 17 L17 20 M4 17 H7 L10 14 M14 10 L17 7 H20 M17 4 L20 7 L17 10",
    /* TextScan */ "M4 8 V4 H8 M16 4 H20 V8 M20 16 V20 H16 M8 20 H4 V16 M8.5 9 H15.5 M12 9 V15.5",
    /* Camera */ "M4 8 A1 1 0 0 1 5 7 H8 L9.5 5 H14.5 L16 7 H19 A1 1 0 0 1 20 8 V18 A1 1 0 0 1 19 19 H5 "
                 "A1 1 0 0 1 4 18 Z M15.5 12.5 A3.5 3.5 0 1 1 8.5 12.5 A3.5 3.5 0 1 1 15.5 12.5",
    /* Loop */ "M4 18 L7.5 6 L11 18 M5.2 14 H9.8 M14 6 V18 H17 A3 3 0 0 0 17 12 H14 M14 12 H16.5 A3 3 0 0 0 16.5 6 H14",
    /* Info */ "M3.5 12 A8.5 8.5 0 1 1 20.5 12 A8.5 8.5 0 1 1 3.5 12 M12 11 V16.5 M12 7.5 V8",
    /* Check */ "M5 12.5 L10 17.5 L19 7",
    /* ChevronRight */ "M9.5 6 L15.5 12 L9.5 18",
    /* Duplicate */ "M8 8 H19 V19 H8 Z M5 16 V5 H16",
    /* Scissors */ "M9 7 A2.5 2.5 0 1 1 4 7 A2.5 2.5 0 1 1 9 7 M9 17 A2.5 2.5 0 1 1 4 17 A2.5 2.5 0 1 1 9 17 "
                   "M8.5 8.5 L20 18 M8.5 15.5 L20 6",
    /* Bookmark */ "M7 4 H17 V20 L12 16 L7 20 Z",
    /* Image */ "M4 5 H20 V19 H4 Z M4 16 L9 11 L13 15 L15.5 12.5 L20 17",
    /* Minimize */ "M5 12 H19",
    /* ZoomIn */ "M4 10.5 A6.5 6.5 0 1 1 17 10.5 A6.5 6.5 0 1 1 4 10.5 M15.2 15.2 L20 20 M10.5 7.5 V13.5 M7.5 10.5 H13.5",
    /* ZoomOut */ "M4 10.5 A6.5 6.5 0 1 1 17 10.5 A6.5 6.5 0 1 1 4 10.5 M15.2 15.2 L20 20 M7.5 10.5 H13.5",
    /* Fit */ "M4 5 H20 V19 H4 Z M8 11 V9 H10 M14 9 H16 V11 M16 13 V15 H14 M10 15 H8 V13",
    /* Rotate */ "M19.5 12 A7.5 7.5 0 1 1 16.5 6 M16.5 2.5 V6.5 H12.5",
    /* Search */ "M4 10.5 A6.5 6.5 0 1 1 17 10.5 A6.5 6.5 0 1 1 4 10.5 M15.2 15.2 L20 20",
    /* Plus */ "M5 12 H19 M12 5 V19",
};

struct Parser {
    const char* p;
    void ws() {
        while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
    }
    bool number(float& out) {
        ws();
        char* end = nullptr;
        out = std::strtof(p, &end);
        if (end == p) return false;
        p = end;
        return true;
    }
};

struct GeometryCache {
    ID2D1Factory* factory = nullptr;
    std::array<wil::com_ptr<ID2D1PathGeometry>, static_cast<size_t>(Icon::Count)> geo;
    wil::com_ptr<ID2D1StrokeStyle> stroke;
};

GeometryCache& cache() {
    static GeometryCache c;  // UI-thread only
    return c;
}

} // namespace

const char* icon_svg_path(Icon icon) { return kPaths[static_cast<size_t>(icon)]; }

bool parse_svg_path(const char* d, ID2D1GeometrySink* sink, float scale) {
    Parser ps{d};
    bool open = false;
    D2D1_POINT_2F cur{0, 0};
    auto pt = [scale](float x, float y) { return D2D1::Point2F(x * scale, y * scale); };
    char cmd = 0;
    while (true) {
        ps.ws();
        if (!*ps.p) break;
        if (std::isalpha(static_cast<unsigned char>(*ps.p))) cmd = *ps.p++;
        float a, b, c, e, f, g, h;
        switch (cmd) {
        case 'M':
            if (!ps.number(a) || !ps.number(b)) return false;
            if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
            cur = {a, b};
            sink->BeginFigure(pt(a, b), D2D1_FIGURE_BEGIN_HOLLOW);
            open = true;
            cmd = 'L';  // implicit lineto after moveto
            break;
        case 'L':
            if (!ps.number(a) || !ps.number(b)) return false;
            cur = {a, b};
            sink->AddLine(pt(a, b));
            break;
        case 'H':
            if (!ps.number(a)) return false;
            cur.x = a;
            sink->AddLine(pt(cur.x, cur.y));
            break;
        case 'V':
            if (!ps.number(a)) return false;
            cur.y = a;
            sink->AddLine(pt(cur.x, cur.y));
            break;
        case 'C':
            if (!ps.number(a) || !ps.number(b) || !ps.number(c) || !ps.number(e) || !ps.number(f) || !ps.number(g))
                return false;
            cur = {f, g};
            sink->AddBezier(D2D1::BezierSegment(pt(a, b), pt(c, e), pt(f, g)));
            break;
        case 'Q':
            if (!ps.number(a) || !ps.number(b) || !ps.number(c) || !ps.number(e)) return false;
            cur = {c, e};
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(pt(a, b), pt(c, e)));
            break;
        case 'A': {
            float rot, large, sweep;
            if (!ps.number(a) || !ps.number(b) || !ps.number(rot) || !ps.number(large) || !ps.number(sweep) ||
                !ps.number(h) || !ps.number(g))
                return false;
            cur = {h, g};
            sink->AddArc(D2D1::ArcSegment(pt(h, g), D2D1::SizeF(a * scale, b * scale), rot,
                                          sweep != 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE
                                                     : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                          large != 0 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            break;
        }
        case 'Z':
            if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            open = false;
            break;
        default: return false;
        }
    }
    if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
    return true;
}

void draw_icon(Graphics& g, ID2D1DeviceContext* dc, Icon icon, float x, float y, float box,
               const tokens::Rgba& color) {
    auto& c = cache();
    if (c.factory != g.d2d_factory()) {
        c = GeometryCache{};
        c.factory = g.d2d_factory();
        D2D1_STROKE_STYLE_PROPERTIES sp{D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                        D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_SOLID, 0.0f};
        g.d2d_factory()->CreateStrokeStyle(sp, nullptr, 0, c.stroke.put());
    }
    auto& geo = c.geo[static_cast<size_t>(icon)];
    if (!geo) {
        g.d2d_factory()->CreatePathGeometry(geo.put());
        wil::com_ptr<ID2D1GeometrySink> sink;
        geo->Open(sink.put());
        parse_svg_path(icon_svg_path(icon), sink.get(), 1.0f);
        sink->Close();
    }
    D2D1_MATRIX_3X2_F old;
    dc->GetTransform(&old);
    const float s = box / 24.0f;
    dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(x, y) * old);
    // Keep the stroke at 1.5 px regardless of box size: compensate for the scale.
    dc->DrawGeometry(geo.get(), g.brush(color), tokens::size::icon_stroke / s * (box / tokens::size::icon), c.stroke.get());
    dc->SetTransform(old);
}

} // namespace dvexo::ui
