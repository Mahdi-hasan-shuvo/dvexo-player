#include "ui/graphics.h"

#include "common/log.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <d3d11.h>
#include <dxgi1_3.h>
#include <wil/resource.h>

namespace dvexo::ui {

// ---------------------------------------------------------------- Graphics

Graphics::Graphics() = default;
Graphics::~Graphics() {
    if (target_) target_->SetRoot(nullptr);
    if (dcomp_) dcomp_->Commit();
}

bool Graphics::prepare(const std::filesystem::path& fonts_dir) {
    if (!create_devices()) return false;
    load_fonts(fonts_dir);
    prepared_ = true;
    return true;
}

bool Graphics::attach(HWND hwnd) {
    if (!prepared_) return false;
    hwnd_ = hwnd;
    dpi_ = static_cast<float>(GetDpiForWindow(hwnd));
    // topmost = TRUE: our visuals compose above child windows (mpv's video swapchain).
    if (FAILED(dcomp_->CreateTargetForHwnd(hwnd_, TRUE, target_.put()))) return false;
    if (FAILED(dcomp_->CreateVisual(root_.put()))) return false;
    target_->SetRoot(root_.get());
    return true;
}

bool Graphics::create_devices() {
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;  // created on a helper thread, used on the UI thread
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                   static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, d3d_.put(), nullptr,
                                   nullptr);
    if (FAILED(hr))
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels,
                               static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, d3d_.put(), nullptr,
                               nullptr);
    if (FAILED(hr)) {
        log::error("D3D11CreateDevice failed {:#x}", static_cast<unsigned>(hr));
        return false;
    }
    auto dxgi = d3d_.query<IDXGIDevice>();
    D2D1_FACTORY_OPTIONS fo{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory3), &fo,
                                 d2d_factory_.put_void())))
        return false;
    if (FAILED(d2d_factory_->CreateDevice(dxgi.get(), d2d_device_.put()))) return false;
    if (FAILED(d2d_device_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc_.put()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                                   reinterpret_cast<IUnknown**>(dwrite_.put()))))
        return false;
    if (FAILED(DCompositionCreateDevice3(d2d_device_.get(), __uuidof(IDCompositionDesktopDevice),
                                         dcomp_.put_void())))
        return false;
    dc_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), brush_.put());
    return true;
}

void Graphics::load_fonts(const std::filesystem::path& fonts_dir) {
    wil::com_ptr<IDWriteFontSetBuilder1> builder;
    if (SUCCEEDED(dwrite_->CreateFontSetBuilder(reinterpret_cast<IDWriteFontSetBuilder**>(builder.put())))) {
        for (const wchar_t* f : {L"InterVariable.ttf", L"NotoSansBengali-Regular.ttf", L"NotoSansBengali-Medium.ttf"}) {
            auto path = fonts_dir / f;
            wil::com_ptr<IDWriteFontFile> file;
            if (SUCCEEDED(dwrite_->CreateFontFileReference(path.c_str(), nullptr, file.put())))
                builder->AddFontFile(file.get());
            else
                log::warn("font missing: {}", path.string());
        }
        wil::com_ptr<IDWriteFontSet> set;
        if (SUCCEEDED(builder->CreateFontSet(set.put()))) dwrite_->CreateFontCollectionFromFontSet(set.get(), fonts_.put());
    }
    if (!fonts_) dwrite_->GetSystemFontCollection(FALSE, reinterpret_cast<IDWriteFontCollection1**>(fonts_.put()));

    // Bengali → bundled Noto Sans Bengali, then the system fallback chain (e.g. Nirmala UI).
    wil::com_ptr<IDWriteFontFallbackBuilder> fb;
    if (SUCCEEDED(dwrite_->CreateFontFallbackBuilder(fb.put()))) {
        DWRITE_UNICODE_RANGE bengali{0x0980, 0x09FF};
        const wchar_t* fam[] = {tokens::type::bengali_family};
        fb->AddMapping(&bengali, 1, fam, 1, fonts_.get());
        wil::com_ptr<IDWriteFontFallback> sys;
        if (SUCCEEDED(dwrite_->GetSystemFontFallback(sys.put()))) fb->AddMappings(sys.get());
        fb->CreateFontFallback(fallback_.put());
    }
}

void Graphics::set_dpi(float dpi) {
    if (dpi == dpi_) return;
    dpi_ = dpi;
    for (auto* l : layers_) l->set_bounds(l->bounds());
}

void Graphics::commit() {
    if (dcomp_) dcomp_->Commit();
}

wil::com_ptr<IDWriteTextFormat> Graphics::text_format(const tokens::type::Style& s, DWRITE_TEXT_ALIGNMENT align) {
    wil::com_ptr<IDWriteTextFormat> f;
    dwrite_->CreateTextFormat(tokens::type::family, fonts_.get(), static_cast<DWRITE_FONT_WEIGHT>(s.weight),
                              DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, s.size, L"en-us", f.put());
    if (!f) return f;
    f->SetTextAlignment(align);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    f->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, tokens::type::line_height, 0.8f);
    if (auto f1 = f.try_query<IDWriteTextFormat1>(); f1 && fallback_) f1->SetFontFallback(fallback_.get());
    // Ellipsis for long (e.g. Bangla) file names.
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    wil::com_ptr<IDWriteInlineObject> ellipsis;
    dwrite_->CreateEllipsisTrimmingSign(f.get(), ellipsis.put());
    f->SetTrimming(&trim, ellipsis.get());
    return f;
}

wil::com_ptr<IDWriteTextLayout> Graphics::layout(std::wstring_view text, const tokens::type::Style& s, float max_w,
                                                 float max_h, DWRITE_TEXT_ALIGNMENT align) {
    auto fmt = text_format(s, align);
    wil::com_ptr<IDWriteTextLayout> l;
    if (!fmt) return l;
    dwrite_->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), fmt.get(), max_w, max_h, l.put());
    if (!l) return l;
    DWRITE_TEXT_RANGE all{0, static_cast<UINT32>(text.size())};
    if (s.tracking != 0.0f)
        if (auto l1 = l.try_query<IDWriteTextLayout1>()) l1->SetCharacterSpacing(0, s.tracking, 0, all);
    if (s.tabular) {
        wil::com_ptr<IDWriteTypography> t;
        if (SUCCEEDED(dwrite_->CreateTypography(t.put()))) {
            t->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
            l->SetTypography(t.get(), all);
        }
    }
    return l;
}

ID2D1SolidColorBrush* Graphics::brush(const tokens::Rgba& c) {
    brush_->SetColor(to_d2d(c));
    return brush_.get();
}

void Graphics::attach(Layer* layer) {
    layers_.push_back(layer);
    reorder();
}

void Graphics::detach(Layer* layer) {
    std::erase(layers_, layer);
    if (root_ && layer->visual_) root_->RemoveVisual(layer->visual_.get());
}

void Graphics::reorder() {
    std::stable_sort(layers_.begin(), layers_.end(), [](Layer* a, Layer* b) { return a->z_ < b->z_; });
    root_->RemoveAllVisuals();
    IDCompositionVisual* prev = nullptr;
    for (auto* l : layers_) {
        root_->AddVisual(l->visual_.get(), TRUE, prev);  // each one above the previous
        prev = l->visual_.get();
    }
}

void Graphics::draw_app_icon(ID2D1DeviceContext* dc, float x, float y, float size) {
    // Pick the stored size at or above what is needed, so it is only ever scaled down.
    D2D1_MATRIX_3X2_F m;
    dc->GetTransform(&m);  // pages are drawn zoomed
    const int need = static_cast<int>(std::ceil(size * scale() * m._11));
    int px = 256;
    for (int s : {128, 64, 48, 40, 32, 24, 20, 16})
        if (s >= need) px = s;
    auto& bmp = app_icons_[px];
    if (!bmp) {
        wil::unique_hicon icon(static_cast<HICON>(
            LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, px, px, LR_DEFAULTCOLOR)));
        ICONINFO info{};
        if (!icon || !GetIconInfo(icon.get(), &info)) return;
        wil::unique_hbitmap color(info.hbmColor), mask(info.hbmMask);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), px, -px, 1, 32, BI_RGB};
        std::vector<uint8_t> bgra(static_cast<size_t>(px) * px * 4);
        wil::unique_hdc_window screen(GetDC(nullptr));
        if (!GetDIBits(screen.get(), color.get(), 0, static_cast<UINT>(px), bgra.data(), &bi, DIB_RGB_COLORS)) return;
        for (size_t i = 0; i < bgra.size(); i += 4)  // straight alpha to premultiplied
            for (size_t c = 0; c < 3; ++c) bgra[i + c] = static_cast<uint8_t>(bgra[i + c] * bgra[i + 3] / 255);
        const auto props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        const auto side = static_cast<UINT32>(px);
        if (FAILED(dc->CreateBitmap({side, side}, bgra.data(), side * 4, props, bmp.put()))) return;
    }
    dc->DrawBitmap(bmp.get(), D2D1::RectF(x, y, x + size, y + size), 1.0f,
                   D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}

// ---------------------------------------------------------------- Layer

Layer::Layer(Graphics& g, int z) : g_(g), z_(z) {
    wil::com_ptr<IDCompositionVisual2> v;
    g_.dcomp()->CreateVisual(v.put());
    visual_ = v.query<IDCompositionVisual3>();
    visual_->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    g_.attach(this);
}

Layer::~Layer() { g_.detach(this); }

void Layer::set_bounds(const RectF& r) {
    bounds_ = r;
    const float s = g_.scale();
    visual_->SetOffsetX(std::round(r.x * s));
    visual_->SetOffsetY(std::round(r.y * s));
    const int w = std::max(1, static_cast<int>(std::ceil(r.w * s)));
    const int h = std::max(1, static_cast<int>(std::ceil(r.h * s)));
    if (w != surface_w_ || h != surface_h_) {
        surface_w_ = w;
        surface_h_ = h;
        recreate_surface();
    }
}

void Layer::recreate_surface() {
    surface_.reset();
    g_.dcomp()->CreateSurface(surface_w_, surface_h_, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                              surface_.put());
    visual_->SetContent(visible_ ? surface_.get() : nullptr);  // resizing must not reveal a hidden layer
}

void Layer::draw(const std::function<void(ID2D1DeviceContext*)>& fn) {
    if (!surface_) return;
    wil::com_ptr<ID2D1DeviceContext> dc;
    POINT offset{};
    if (FAILED(surface_->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &offset))) return;
    const float s = g_.scale();
    dc->SetDpi(g_.dpi(), g_.dpi());
    dc->SetTransform(D2D1::Matrix3x2F::Translation(offset.x / s, offset.y / s));
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);  // transparent target: no ClearType
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    fn(dc.get());
    surface_->EndDraw();
}

void Layer::fade_to(float opacity, int duration_ms) {
    const float from = opacity_;
    opacity_ = opacity;
    if (duration_ms <= 0 || from == opacity) {
        visual_->SetOpacity(opacity);
        return;
    }
    // Ease-out cubic: v(t) = a + d*(3u - 3u^2 + u^3), u = t/T. Runs entirely in the compositor.
    wil::com_ptr<IDCompositionAnimation> anim;
    if (FAILED(g_.dcomp()->CreateAnimation(anim.put()))) {
        visual_->SetOpacity(opacity);
        return;
    }
    const double T = duration_ms / 1000.0, d = opacity - from;
    anim->AddCubic(0.0, from, static_cast<float>(3 * d / T), static_cast<float>(-3 * d / (T * T)),
                   static_cast<float>(d / (T * T * T)));
    anim->End(T, opacity);
    visual_->SetOpacity(anim.get());
}

void Layer::set_visible(bool v) {
    if (v == visible_) return;
    visible_ = v;
    visual_->SetContent(v ? surface_.get() : nullptr);
}

} // namespace dvexo::ui
