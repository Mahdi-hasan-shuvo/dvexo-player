#pragma once
// Graphics: the shared D3D11 / Direct2D / DirectWrite / DirectComposition devices
// for one top-level window, plus Layer (a composition visual with its own surface).
//
// Rendering model: layers are redrawn only when their content changes. Show/hide
// fades run in the system compositor (IDCompositionAnimation), so a hidden or static
// overlay costs no CPU or GPU work from this process while video plays.
#include "ui/tokens.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <vector>

#include <wil/com.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite_3.h>

namespace dvexo::ui {

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
    [[nodiscard]] bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    [[nodiscard]] float right() const { return x + w; }
    [[nodiscard]] float bottom() const { return y + h; }
    [[nodiscard]] D2D1_RECT_F d2d() const { return {x, y, x + w, y + h}; }
};

inline D2D1_COLOR_F to_d2d(const tokens::Rgba& c) { return {c.r, c.g, c.b, c.a}; }

class Graphics;

class Layer {
public:
    Layer(Graphics& g, int z);
    ~Layer();
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

    // Position/size in DIPs relative to the window client area.
    void set_bounds(const RectF& r);
    [[nodiscard]] const RectF& bounds() const { return bounds_; }

    // Redraws the whole layer. `draw` receives the context with a transform already set so that
    // (0,0) is the layer's top-left in DIPs. Content is cleared to transparent first.
    void draw(const std::function<void(ID2D1DeviceContext* dc)>& draw);

    // Opacity, animated by the compositor when duration_ms > 0 (ease-out).
    void fade_to(float opacity, int duration_ms);
    [[nodiscard]] float target_opacity() const { return opacity_; }
    void set_visible(bool v);

private:
    friend class Graphics;
    void recreate_surface();

    Graphics& g_;
    wil::com_ptr<IDCompositionVisual3> visual_;
    wil::com_ptr<IDCompositionSurface> surface_;
    RectF bounds_;
    int surface_w_ = 0, surface_h_ = 0;  // physical pixels
    float opacity_ = 1.0f;
    bool visible_ = true;
    int z_ = 0;
};

class Graphics {
public:
    Graphics();
    ~Graphics();
    Graphics(const Graphics&) = delete;
    Graphics& operator=(const Graphics&) = delete;

    // Step 1, any thread: D3D11/D2D/DirectWrite/DirectComposition devices and bundled fonts.
    // This is the slow part (driver load), so callers run it off the UI thread.
    bool prepare(const std::filesystem::path& fonts_dir);
    // Step 2, UI thread: a DirectComposition target drawn above the window's child windows.
    bool attach(HWND hwnd);
    void set_dpi(float dpi);
    [[nodiscard]] float dpi() const { return dpi_; }
    [[nodiscard]] float scale() const { return dpi_ / 96.0f; }
    void commit();  // applies all pending visual changes in one batch

    ID2D1DeviceContext* dc() const { return dc_.get(); }
    ID2D1Factory3* d2d_factory() const { return d2d_factory_.get(); }
    IDWriteFactory5* dwrite() const { return dwrite_.get(); }
    IDCompositionDesktopDevice* dcomp() const { return dcomp_.get(); }
    ID3D11Device* d3d() const { return d3d_.get(); }

    // Text formats from the bundled font collection (Inter, Bengali fallback to Noto Sans Bengali).
    wil::com_ptr<IDWriteTextFormat> text_format(const tokens::type::Style& style,
                                                DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    // Layout with typography (tracking + optional tabular numerals) applied.
    wil::com_ptr<IDWriteTextLayout> layout(std::wstring_view text, const tokens::type::Style& style, float max_w,
                                           float max_h = 1000.0f,
                                           DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);

    // The app icon (icon resource 1 of the exe), drawn into a square of `size` DIPs.
    void draw_app_icon(ID2D1DeviceContext* dc, float x, float y, float size);

    ID2D1SolidColorBrush* brush(const tokens::Rgba& c);  // shared brush, color set per call

    // Called by layers.
    void attach(Layer* layer);
    void detach(Layer* layer);

private:
    bool create_devices();
    bool prepared_ = false;
    void load_fonts(const std::filesystem::path& fonts_dir);
    void reorder();

    HWND hwnd_ = nullptr;
    float dpi_ = 96.0f;
    wil::com_ptr<ID3D11Device> d3d_;
    wil::com_ptr<ID2D1Factory3> d2d_factory_;
    wil::com_ptr<ID2D1Device2> d2d_device_;
    wil::com_ptr<ID2D1DeviceContext> dc_;
    wil::com_ptr<IDWriteFactory5> dwrite_;
    wil::com_ptr<IDWriteFontCollection1> fonts_;
    wil::com_ptr<IDWriteFontFallback> fallback_;
    wil::com_ptr<IDCompositionDesktopDevice> dcomp_;
    wil::com_ptr<IDCompositionTarget> target_;
    wil::com_ptr<IDCompositionVisual2> root_;
    wil::com_ptr<ID2D1SolidColorBrush> brush_;
    std::map<int, wil::com_ptr<ID2D1Bitmap1>> app_icons_;  // by source size in pixels
    std::vector<Layer*> layers_;
};

} // namespace dvexo::ui
