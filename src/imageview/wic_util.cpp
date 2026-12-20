#include "imageview/wic_util.h"

#include "common/paths.h"

#include <format>

namespace dvexo::imageview::detail {

Result<wil::com_ptr<IWICImagingFactory>> factory() {
    wil::com_ptr<IWICImagingFactory> f;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (FAILED(hr)) return hr_error("create WIC factory", hr);
    return f;
}

Error hr_error(const char* what, HRESULT hr) {
    if (hr == WINCODEC_ERR_COMPONENTNOTFOUND)
        return Error{std::format("{}: no installed decoder for this format", what)};
    if (hr == CO_E_NOTINITIALIZED)
        return Error{std::format("{}: COM is not initialized on this thread", what)};
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
        return Error{std::format("{}: file not found", what)};
    return Error{std::format("{}: HRESULT 0x{:08X}", what, static_cast<uint32_t>(hr))};
}

Result<wil::com_ptr<IWICBitmapDecoder>> open_decoder(IWICImagingFactory* f,
                                                     const std::filesystem::path& path) {
    const std::wstring p = paths::long_path(path);
    wil::com_ptr<IWICBitmapDecoder> dec;
    HRESULT hr =
        f->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
    if (FAILED(hr)) return hr_error("open image", hr);
    return dec;
}

std::optional<PROPVARIANT> query(IWICMetadataQueryReader* r, const wchar_t* name) {
    if (!r) return std::nullopt;
    PROPVARIANT v;
    PropVariantInit(&v);
    if (FAILED(r->GetMetadataByName(name, &v))) {
        PropVariantClear(&v);
        return std::nullopt;
    }
    return v;
}

std::optional<uint32_t> query_uint(IWICMetadataQueryReader* r, const wchar_t* name) {
    auto v = query(r, name);
    if (!v) return std::nullopt;
    std::optional<uint32_t> out;
    switch (v->vt) {
    case VT_UI1:
        out = v->bVal;
        break;
    case VT_UI2:
        out = v->uiVal;
        break;
    case VT_UI4:
        out = v->ulVal;
        break;
    case VT_I2:
        out = static_cast<uint32_t>(v->iVal);
        break;
    case VT_I4:
        out = static_cast<uint32_t>(v->lVal);
        break;
    case VT_UI2 | VT_VECTOR:
        if (v->caui.cElems > 0) out = v->caui.pElems[0];
        break;
    default:
        break;
    }
    PropVariantClear(&*v);
    return out;
}

int read_orientation(IWICBitmapFrameDecode* frame) {
    wil::com_ptr<IWICMetadataQueryReader> r;
    if (FAILED(frame->GetMetadataQueryReader(&r))) return 1;
    for (const wchar_t* q : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}", L"System.Photo.Orientation"}) {
        if (auto o = query_uint(r.get(), q); o && *o >= 1 && *o <= 8) return static_cast<int>(*o);
    }
    return 1;
}

namespace {
template <typename F> std::wstring two_call(F&& f) {
    UINT n = 0;
    if (FAILED(f(0u, static_cast<WCHAR*>(nullptr), &n)) || n == 0) return {};
    std::wstring s(n, L'\0');
    if (FAILED(f(n, s.data(), &n))) return {};
    while (!s.empty() && s.back() == L'\0')
        s.pop_back();
    return s;
}
} // namespace

std::wstring decoder_friendly_name(IWICBitmapDecoder* d) {
    wil::com_ptr<IWICBitmapDecoderInfo> info;
    if (FAILED(d->GetDecoderInfo(&info))) return {};
    return two_call([&](UINT c, WCHAR* b, UINT* n) { return info->GetFriendlyName(c, b, n); });
}

std::wstring decoder_mime_types(IWICBitmapDecoder* d) {
    wil::com_ptr<IWICBitmapDecoderInfo> info;
    if (FAILED(d->GetDecoderInfo(&info))) return {};
    return two_call([&](UINT c, WCHAR* b, UINT* n) { return info->GetMimeTypes(c, b, n); });
}

bool is_gif(IWICBitmapDecoder* d) {
    GUID fmt{};
    return SUCCEEDED(d->GetContainerFormat(&fmt)) && fmt == GUID_ContainerFormatGif;
}

} // namespace dvexo::imageview::detail
