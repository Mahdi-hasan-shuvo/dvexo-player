#include "imageview/image_metadata.h"

#include "common/paths.h"
#include "common/strings.h"
#include "imageview/wic_util.h"

#include <cmath>
#include <format>
#include <vector>

namespace dvexo::imageview {

using namespace detail;

namespace {

uint32_t be32(const uint8_t* p) {
    return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) | (uint32_t{p[2]} << 8) | p[3];
}

std::wstring trim(std::wstring s) {
    while (!s.empty() && (s.back() == L'\0' || iswspace(s.back())))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && iswspace(s[i]))
        ++i;
    return s.substr(i);
}

std::optional<std::wstring> as_string(const PROPVARIANT& v) {
    switch (v.vt) {
    case VT_LPWSTR:
        return v.pwszVal ? trim(v.pwszVal) : std::wstring();
    case VT_LPSTR:
        return v.pszVal ? trim(widen(v.pszVal)) : std::wstring();
    case VT_FILETIME: {
        SYSTEMTIME st{};
        if (!FileTimeToSystemTime(&v.filetime, &st)) return std::nullopt;
        return std::format(L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}", st.wYear, st.wMonth, st.wDay, st.wHour,
                           st.wMinute, st.wSecond);
    }
    default:
        return std::nullopt;
    }
}

std::optional<double> as_double(const PROPVARIANT& v) {
    switch (v.vt) {
    case VT_UI8: { // unsigned rational: low = numerator, high = denominator
        const double num = v.uhVal.LowPart, den = v.uhVal.HighPart;
        if (den == 0) return std::nullopt;
        return num / den;
    }
    case VT_I8: {
        const double num = static_cast<int32_t>(v.hVal.LowPart), den = static_cast<int32_t>(v.hVal.HighPart);
        if (den == 0) return std::nullopt;
        return num / den;
    }
    case VT_R8:
        return v.dblVal;
    case VT_R4:
        return v.fltVal;
    case VT_UI2:
        return v.uiVal;
    case VT_UI4:
        return v.ulVal;
    case VT_UI2 | VT_VECTOR:
        if (v.caui.cElems) return v.caui.pElems[0];
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

template <typename T, typename Conv>
std::optional<T> first_of(IWICMetadataQueryReader* r, std::initializer_list<const wchar_t*> names,
                          Conv conv) {
    for (const wchar_t* n : names) {
        if (auto v = query(r, n)) {
            auto out = conv(*v);
            PropVariantClear(&*v);
            if (out) return out;
        }
    }
    return std::nullopt;
}

bool exists_query(IWICMetadataQueryReader* r, const wchar_t* name) {
    if (auto v = query(r, name)) {
        PropVariantClear(&*v);
        return true;
    }
    return false;
}

std::wstring color_profile_of(IWICImagingFactory* f, IWICBitmapFrameDecode* frame) {
    UINT count = 0;
    if (FAILED(frame->GetColorContexts(0, nullptr, &count)) || count == 0) return {};
    count = std::min(count, 8u);
    std::vector<wil::com_ptr<IWICColorContext>> owned(count);
    std::vector<IWICColorContext*> raw(count);
    for (UINT i = 0; i < count; ++i) {
        if (FAILED(f->CreateColorContext(&owned[i]))) return {};
        raw[i] = owned[i].get();
    }
    UINT got = 0;
    if (FAILED(frame->GetColorContexts(count, raw.data(), &got))) return {};
    for (UINT i = 0; i < got; ++i) {
        WICColorContextType type{};
        if (FAILED(raw[i]->GetType(&type))) continue;
        if (type == WICColorContextProfile) {
            UINT n = 0;
            if (FAILED(raw[i]->GetProfileBytes(0, nullptr, &n)) || n == 0 || n > 16u * 1024 * 1024) continue;
            std::vector<uint8_t> bytes(n);
            if (FAILED(raw[i]->GetProfileBytes(n, bytes.data(), &n))) continue;
            auto d = parse_icc_description(bytes);
            if (!d.empty()) return d;
            return L"Embedded ICC profile";
        }
        if (type == WICColorContextExifColorSpace) {
            UINT cs = 0;
            if (SUCCEEDED(raw[i]->GetExifColorSpace(&cs))) {
                if (cs == 1) return L"sRGB";
                if (cs == 2) return L"Adobe RGB";
            }
        }
    }
    return {};
}

} // namespace

std::wstring ImageMetadata::exposure_text() const {
    if (!exposure_s || *exposure_s <= 0) return {};
    const double e = *exposure_s;
    if (e < 0.5) {
        const double inv = 1.0 / e;
        return std::format(L"1/{} s", static_cast<long long>(std::llround(inv)));
    }
    if (std::fabs(e - std::round(e)) < 1e-6)
        return std::format(L"{} s", static_cast<long long>(std::llround(e)));
    return std::format(L"{:.1f} s", e);
}

std::wstring normalize_exif_date(std::wstring_view s) {
    std::wstring out(s);
    if (out.size() >= 19 && out[4] == L':' && out[7] == L':' && out[10] == L' ') {
        out[4] = L'-';
        out[7] = L'-';
        out.resize(19);
    }
    return out;
}

std::wstring parse_icc_description(std::span<const uint8_t> icc) {
    if (icc.size() < 132) return {};
    const uint32_t tags = be32(icc.data() + 128);
    if (tags > 1000 || 132 + static_cast<size_t>(tags) * 12 > icc.size()) return {};
    for (uint32_t i = 0; i < tags; ++i) {
        const uint8_t* t = icc.data() + 132 + i * 12;
        if (be32(t) != 0x64657363) continue; // 'desc'
        const size_t off = be32(t + 4), size = be32(t + 8);
        if (off > icc.size() || size > icc.size() - off || size < 12) return {};
        const uint8_t* d = icc.data() + off;
        const uint32_t type = be32(d);
        if (type == 0x64657363) { // textDescriptionType
            const size_t n = be32(d + 8);
            if (n == 0 || n > size - 12) return {};
            std::string ascii(reinterpret_cast<const char*>(d + 12), n);
            while (!ascii.empty() && ascii.back() == '\0')
                ascii.pop_back();
            return widen(ascii);
        }
        if (type == 0x6D6C7563 && size >= 16) { // 'mluc'
            const uint32_t count = be32(d + 8), rec = be32(d + 12);
            if (rec < 12 || count == 0 || 16 + static_cast<size_t>(count) * rec > size) return {};
            size_t pick = 0;
            for (uint32_t k = 0; k < count; ++k) {
                const uint8_t* r = d + 16 + k * rec;
                if (r[0] == 'e' && r[1] == 'n') {
                    pick = k;
                    break;
                }
            }
            const uint8_t* r = d + 16 + pick * rec;
            const size_t len = be32(r + 4), soff = be32(r + 8);
            if (soff > size || len > size - soff) return {};
            std::wstring s;
            for (size_t j = 0; j + 1 < len; j += 2)
                s.push_back(static_cast<wchar_t>((d[soff + j] << 8) | d[soff + j + 1]));
            while (!s.empty() && s.back() == L'\0')
                s.pop_back();
            return s;
        }
        return {};
    }
    return {};
}

Result<ImageMetadata> read_metadata(const std::filesystem::path& path) {
    auto f = factory();
    if (!f) return Error{f.error()};
    auto dec = open_decoder(f.value().get(), path);
    if (!dec) return Error{dec.error()};
    wil::com_ptr<IWICBitmapFrameDecode> frame;
    HRESULT hr = dec.value()->GetFrame(0, &frame);
    if (FAILED(hr)) return hr_error("read frame", hr);

    ImageMetadata m;
    auto info = probe(path);
    if (!info) return Error{info.error()};
    m.info = info.value();

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(paths::long_path(path).c_str(), GetFileExInfoStandard, &fad))
        m.file_size = (uint64_t{fad.nFileSizeHigh} << 32) | fad.nFileSizeLow;

    wil::com_ptr<IWICMetadataQueryReader> r;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&r))) {
        auto* q = r.get();
        m.camera_make =
            first_of<std::wstring>(
                q, {L"System.Photo.CameraManufacturer", L"/app1/ifd/{ushort=271}", L"/ifd/{ushort=271}"},
                as_string)
                .value_or(L"");
        m.camera_model =
            first_of<std::wstring>(
                q, {L"System.Photo.CameraModel", L"/app1/ifd/{ushort=272}", L"/ifd/{ushort=272}"}, as_string)
                .value_or(L"");
        m.date_taken = normalize_exif_date(
            first_of<std::wstring>(
                q, {L"/app1/ifd/exif/{ushort=36867}", L"/ifd/exif/{ushort=36867}", L"System.Photo.DateTaken"},
                as_string)
                .value_or(L""));
        m.exposure_s = first_of<double>(
            q, {L"/app1/ifd/exif/{ushort=33434}", L"/ifd/exif/{ushort=33434}", L"System.Photo.ExposureTime"},
            as_double);
        m.f_number = first_of<double>(
            q, {L"/app1/ifd/exif/{ushort=33437}", L"/ifd/exif/{ushort=33437}", L"System.Photo.FNumber"},
            as_double);
        if (auto iso = first_of<double>(
                q, {L"/app1/ifd/exif/{ushort=34855}", L"/ifd/exif/{ushort=34855}", L"System.Photo.ISOSpeed"},
                as_double))
            m.iso = static_cast<uint32_t>(*iso);
        m.focal_length_mm = first_of<double>(
            q, {L"/app1/ifd/exif/{ushort=37386}", L"/ifd/exif/{ushort=37386}", L"System.Photo.FocalLength"},
            as_double);
        m.has_gps = exists_query(q, L"/app1/ifd/gps") || exists_query(q, L"/ifd/gps") ||
                    exists_query(q, L"System.GPS.Latitude");
    }
    m.color_profile = color_profile_of(f.value().get(), frame.get());
    return m;
}

} // namespace dvexo::imageview
