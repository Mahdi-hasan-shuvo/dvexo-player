#include "image_writer.h"

#include <propidl.h>
#include <wincodec.h>

#include <wil/com.h>
#include <wil/result.h>
#include <windows.h>

namespace dvexo::test {

Bgra quadrant_color(int x, int y, int w, int h) {
    const bool right = x >= w / 2, bottom = y >= h / 2;
    if (!right && !bottom) return {0, 0, 255, 255};
    if (right && !bottom) return {0, 255, 0, 255};
    if (!right && bottom) return {255, 0, 0, 255};
    return {255, 255, 255, 255};
}

namespace {

void set_meta(IWICMetadataQueryWriter* w, const wchar_t* name, PROPVARIANT& v) {
    THROW_IF_FAILED(w->SetMetadataByName(name, &v));
    PropVariantClear(&v);
}

void set_u2(IWICMetadataQueryWriter* w, const wchar_t* name, USHORT val) {
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_UI2;
    v.uiVal = val;
    set_meta(w, name, v);
}

void set_rational(IWICMetadataQueryWriter* w, const wchar_t* name, ULONG num, ULONG den) {
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_UI8;
    v.uhVal.LowPart = num;
    v.uhVal.HighPart = den;
    set_meta(w, name, v);
}

void set_str(IWICMetadataQueryWriter* w, const wchar_t* name, const std::string& s) {
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_LPSTR;
    v.pszVal = static_cast<LPSTR>(CoTaskMemAlloc(s.size() + 1));
    memcpy(v.pszVal, s.c_str(), s.size() + 1);
    set_meta(w, name, v);
}

} // namespace

void write_image(const std::filesystem::path& path, Format fmt, int w, int h,
                 const std::vector<PixelFn>& frames, const WriteOptions& opt, int gif_delay_cs) {
    auto f = wil::CoCreateInstance<IWICImagingFactory>(CLSID_WICImagingFactory);
    const GUID* container = nullptr;
    switch (fmt) {
    case Format::Png:
        container = &GUID_ContainerFormatPng;
        break;
    case Format::Jpeg:
        container = &GUID_ContainerFormatJpeg;
        break;
    case Format::Tiff:
        container = &GUID_ContainerFormatTiff;
        break;
    case Format::Bmp:
        container = &GUID_ContainerFormatBmp;
        break;
    case Format::Gif:
        container = &GUID_ContainerFormatGif;
        break;
    }
    wil::com_ptr<IWICStream> stream;
    THROW_IF_FAILED(f->CreateStream(&stream));
    THROW_IF_FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
    wil::com_ptr<IWICBitmapEncoder> enc;
    THROW_IF_FAILED(f->CreateEncoder(*container, nullptr, &enc));
    THROW_IF_FAILED(enc->Initialize(stream.get(), WICBitmapEncoderNoCache));

    const size_t count = fmt == Format::Gif ? frames.size() : 1;
    for (size_t i = 0; i < count; ++i) {
        std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                Bgra c = frames[i](x, y);
                uint8_t* p = &px[(static_cast<size_t>(y) * w + x) * 4];
                p[0] = c.b;
                p[1] = c.g;
                p[2] = c.r;
                p[3] = c.a;
            }
        wil::com_ptr<IWICBitmap> bmp;
        THROW_IF_FAILED(f->CreateBitmapFromMemory(static_cast<UINT>(w), static_cast<UINT>(h),
                                                  GUID_WICPixelFormat32bppBGRA, static_cast<UINT>(w * 4),
                                                  static_cast<UINT>(px.size()), px.data(), &bmp));
        wil::com_ptr<IWICBitmapFrameEncode> frame;
        wil::com_ptr<IPropertyBag2> props;
        THROW_IF_FAILED(enc->CreateNewFrame(&frame, &props));
        THROW_IF_FAILED(frame->Initialize(props.get()));
        THROW_IF_FAILED(frame->SetSize(static_cast<UINT>(w), static_cast<UINT>(h)));

        wil::com_ptr<IWICBitmapSource> src = bmp.query<IWICBitmapSource>();
        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
        if (fmt == Format::Gif) {
            wil::com_ptr<IWICPalette> pal;
            THROW_IF_FAILED(f->CreatePalette(&pal));
            THROW_IF_FAILED(pal->InitializeFromBitmap(bmp.get(), 16, FALSE));
            wil::com_ptr<IWICFormatConverter> conv;
            THROW_IF_FAILED(f->CreateFormatConverter(&conv));
            THROW_IF_FAILED(conv->Initialize(bmp.get(), GUID_WICPixelFormat8bppIndexed,
                                             WICBitmapDitherTypeNone, pal.get(), 0.0,
                                             WICBitmapPaletteTypeCustom));
            THROW_IF_FAILED(frame->SetPalette(pal.get()));
            pf = GUID_WICPixelFormat8bppIndexed;
            src = conv.query<IWICBitmapSource>();
        } else if (fmt == Format::Jpeg) {
            pf = GUID_WICPixelFormat24bppBGR;
            wil::com_ptr<IWICFormatConverter> conv;
            THROW_IF_FAILED(f->CreateFormatConverter(&conv));
            THROW_IF_FAILED(conv->Initialize(bmp.get(), pf, WICBitmapDitherTypeNone, nullptr, 0.0,
                                             WICBitmapPaletteTypeCustom));
            src = conv.query<IWICBitmapSource>();
        }
        THROW_IF_FAILED(frame->SetPixelFormat(&pf));

        wil::com_ptr<IWICMetadataQueryWriter> mw;
        if (SUCCEEDED(frame->GetMetadataQueryWriter(&mw))) {
            const std::wstring ifd = fmt == Format::Jpeg ? L"/app1/ifd" : L"/ifd";
            if (fmt == Format::Gif) {
                set_u2(mw.get(), L"/grctlext/Delay", static_cast<USHORT>(gif_delay_cs));
            } else if (fmt == Format::Jpeg || fmt == Format::Tiff) {
                if (opt.orientation)
                    set_u2(mw.get(), (ifd + L"/{ushort=274}").c_str(), static_cast<USHORT>(opt.orientation));
                if (!opt.make.empty()) set_str(mw.get(), (ifd + L"/{ushort=271}").c_str(), opt.make);
                if (!opt.model.empty()) set_str(mw.get(), (ifd + L"/{ushort=272}").c_str(), opt.model);
                if (opt.exif_exposure) {
                    set_rational(mw.get(), (ifd + L"/exif/{ushort=33434}").c_str(), 1, 125);
                    set_rational(mw.get(), (ifd + L"/exif/{ushort=33437}").c_str(), 28, 10);
                    set_u2(mw.get(), (ifd + L"/exif/{ushort=34855}").c_str(), 400);
                    set_rational(mw.get(), (ifd + L"/exif/{ushort=37386}").c_str(), 35, 1);
                    set_str(mw.get(), (ifd + L"/exif/{ushort=36867}").c_str(), "2024:05:01 10:20:30");
                }
            }
        }
        THROW_IF_FAILED(frame->WriteSource(src.get(), nullptr));
        THROW_IF_FAILED(frame->Commit());
    }
    THROW_IF_FAILED(enc->Commit());
}

} // namespace dvexo::test

#include "common/paths.h"

namespace dvexo::test {
std::filesystem::path fresh_dir(const wchar_t* name) {
    auto d = paths::exe_dir() / L"test_tmp" / name;
    std::error_code ec;
    std::filesystem::remove_all(d, ec);
    std::filesystem::create_directories(d);
    return d;
}
ComInit::ComInit() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
ComInit::~ComInit() {
    if (SUCCEEDED(hr)) CoUninitialize();
}
} // namespace dvexo::test
