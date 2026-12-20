#include "text_render.h"

#include <cstring>
#include <wincodec.h>

#include <d2d1.h>
#include <dwrite_3.h>
#include <wil/com.h>
#include <wil/result.h>

namespace dvexo::test {

ocr::BgraBuffer render_text(const std::wstring& text, const TextRenderOptions& opt) {
    auto wic = wil::CoCreateInstance<IWICImagingFactory>(CLSID_WICImagingFactory);
    wil::com_ptr<IWICBitmap> bmp;
    THROW_IF_FAILED(wic->CreateBitmap(static_cast<UINT>(opt.width), static_cast<UINT>(opt.height),
                                      GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp));
    wil::com_ptr<ID2D1Factory> d2d;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.put()));
    auto props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    wil::com_ptr<ID2D1RenderTarget> rt;
    THROW_IF_FAILED(d2d->CreateWicBitmapRenderTarget(bmp.get(), props, &rt));

    wil::com_ptr<IDWriteFactory5> dw;
    THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                                        reinterpret_cast<IUnknown**>(dw.put())));
    wil::com_ptr<IDWriteFontCollection1> collection;
    if (!opt.font_file.empty()) {
        wil::com_ptr<IDWriteFontSetBuilder1> builder;
        THROW_IF_FAILED(dw->CreateFontSetBuilder(&builder));
        wil::com_ptr<IDWriteFontFile> file;
        THROW_IF_FAILED(dw->CreateFontFileReference(opt.font_file.c_str(), nullptr, &file));
        THROW_IF_FAILED(builder->AddFontFile(file.get()));
        wil::com_ptr<IDWriteFontSet> set;
        THROW_IF_FAILED(builder->CreateFontSet(&set));
        THROW_IF_FAILED(dw->CreateFontCollectionFromFontSet(set.get(), &collection));
    }
    wil::com_ptr<IDWriteTextFormat> fmt;
    THROW_IF_FAILED(dw->CreateTextFormat(opt.family.c_str(), collection.get(), DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, opt.font_px,
                                         L"en-us", &fmt));
    wil::com_ptr<ID2D1SolidColorBrush> brush;
    THROW_IF_FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), &brush));
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(D2D1::ColorF::White));
    rt->DrawText(text.c_str(), static_cast<UINT32>(text.size()), fmt.get(),
                 D2D1::RectF(opt.x, opt.y, static_cast<float>(opt.width), static_cast<float>(opt.height)),
                 brush.get());
    THROW_IF_FAILED(rt->EndDraw());

    ocr::BgraBuffer out;
    out.width = opt.width;
    out.height = opt.height;
    out.pixels.resize(static_cast<size_t>(opt.width) * opt.height * 4);
    THROW_IF_FAILED(bmp->CopyPixels(nullptr, static_cast<UINT>(opt.width * 4),
                                    static_cast<UINT>(out.pixels.size()), out.pixels.data()));
    return out;
}

int count_dark_pixels(const ocr::BgraBuffer& b) {
    int n = 0;
    for (size_t i = 0; i + 3 < b.pixels.size(); i += 4)
        if (b.pixels[i] < 128 && b.pixels[i + 1] < 128 && b.pixels[i + 2] < 128) ++n;
    return n;
}

} // namespace dvexo::test
