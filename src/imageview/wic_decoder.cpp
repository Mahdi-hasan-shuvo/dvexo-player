#include "imageview/wic_decoder.h"

#include "common/strings.h"
#include "imageview/orientation.h"
#include "imageview/wic_util.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace dvexo::imageview {

using namespace detail;

void fit_within(int w, int h, int max_edge, int& ow, int& oh) {
    ow = w;
    oh = h;
    if (max_edge <= 0 || w <= 0 || h <= 0 || std::max(w, h) <= max_edge) return;
    const double s = static_cast<double>(max_edge) / std::max(w, h);
    ow = std::max(1, static_cast<int>(std::lround(w * s)));
    oh = std::max(1, static_cast<int>(std::lround(h * s)));
}

namespace {

struct Pipeline {
    wil::com_ptr<IWICBitmapSource> source;
    ImageInfo info;
    int width = 0, height = 0;
};

Result<ImageInfo> make_info(IWICBitmapDecoder* dec, IWICBitmapFrameDecode* frame) {
    ImageInfo info;
    UINT w = 0, h = 0;
    HRESULT hr = frame->GetSize(&w, &h);
    if (FAILED(hr)) return hr_error("read image size", hr);
    if (w == 0 || h == 0) return Error{"image has no pixels"};
    info.raw_width = static_cast<int>(w);
    info.raw_height = static_cast<int>(h);
    info.orientation = read_orientation(frame);
    const bool swap = orientation_transform(info.orientation).swaps_axes();
    info.width = swap ? info.raw_height : info.raw_width;
    info.height = swap ? info.raw_width : info.raw_height;
    UINT n = 1;
    if (SUCCEEDED(dec->GetFrameCount(&n))) info.frame_count = n;
    info.animated = is_gif(dec) && info.frame_count > 1;
    info.container = decoder_friendly_name(dec);
    info.mime_types = decoder_mime_types(dec);
    return info;
}

Result<wil::com_ptr<IWICBitmapSource>> flip_rotate(IWICImagingFactory* f, IWICBitmapSource* src,
                                                   WICBitmapTransformOptions opt) {
    // The rotator asks its source for one column at a time. A decoder would restart from the top for
    // each request (3 s for a 1.6 MP phone photo), so give it decoded pixels.
    wil::com_ptr<IWICBitmap> cached;
    wil::com_ptr<IWICBitmapFlipRotator> fr;
    HRESULT hr = f->CreateBitmapFromSource(src, WICBitmapCacheOnLoad, &cached);
    if (SUCCEEDED(hr)) hr = f->CreateBitmapFlipRotator(&fr);
    if (SUCCEEDED(hr)) hr = fr->Initialize(cached.get(), opt);
    if (FAILED(hr)) return hr_error("orient image", hr);
    return fr.query<IWICBitmapSource>();
}

Result<Pipeline> build(const std::filesystem::path& path, const DecodeOptions& opt, IWICImagingFactory* f) {
    auto dec = open_decoder(f, path);
    if (!dec) return Error{dec.error()};
    wil::com_ptr<IWICBitmapFrameDecode> frame;
    HRESULT hr = dec.value()->GetFrame(opt.frame, &frame);
    if (FAILED(hr)) return hr_error("read frame", hr);
    auto info = make_info(dec.value().get(), frame.get());
    if (!info) return Error{info.error()};

    Pipeline p;
    p.info = info.value();
    wil::com_ptr<IWICBitmapSource> src = frame.query<IWICBitmapSource>();
    UINT sw = static_cast<UINT>(p.info.raw_width), sh = static_cast<UINT>(p.info.raw_height);

    if (opt.allow_embedded_thumbnail && opt.max_edge > 0) {
        wil::com_ptr<IWICBitmapSource> thumb;
        UINT tw = 0, th = 0;
        if (SUCCEEDED(frame->GetThumbnail(&thumb)) && SUCCEEDED(thumb->GetSize(&tw, &th)) &&
            static_cast<int>(std::max(tw, th)) >= opt.max_edge) {
            src = thumb;
            sw = tw;
            sh = th;
        }
    }

    // 1) Scale in stored orientation. Fant mode lets the WIC scaler use the decoder's
    //    IWICBitmapSourceTransform (JPEG DCT scaling); HighQualityCubic does not.
    //    Measured on a 24 MP JPEG (Debug): full 55 ms, 1920 px 47 ms, 256 px 17 ms
    //    (HighQualityCubic: 131 / 113 ms).
    int ow = 0, oh = 0;
    fit_within(static_cast<int>(sw), static_cast<int>(sh), opt.max_edge, ow, oh);
    if (ow != static_cast<int>(sw) || oh != static_cast<int>(sh)) {
        wil::com_ptr<IWICBitmapScaler> scaler;
        hr = f->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr))
            hr = scaler->Initialize(src.get(), static_cast<UINT>(ow), static_cast<UINT>(oh),
                                    WICBitmapInterpolationModeFant);
        if (FAILED(hr)) return hr_error("scale image", hr);
        src = scaler.query<IWICBitmapSource>();
    }

    // 2) Orientation: rotation and mirror as two explicit steps (order is defined by us,
    //    not by how WIC combines flags).
    if (opt.apply_orientation && p.info.orientation != 1) {
        const auto t = orientation_transform(p.info.orientation);
        static constexpr WICBitmapTransformOptions kRot[4] = {
            WICBitmapTransformRotate0, WICBitmapTransformRotate90, WICBitmapTransformRotate180,
            WICBitmapTransformRotate270};
        if (t.quarter_turns_cw) {
            auto r = flip_rotate(f, src.get(), kRot[t.quarter_turns_cw]);
            if (!r) return Error{r.error()};
            src = r.value();
        }
        if (t.flip_horizontal) {
            auto r = flip_rotate(f, src.get(), WICBitmapTransformFlipHorizontal);
            if (!r) return Error{r.error()};
            src = r.value();
        }
    }

    // 3) Premultiplied BGRA for Direct2D.
    wil::com_ptr<IWICFormatConverter> conv;
    hr = f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr))
        hr = conv->Initialize(src.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                              WICBitmapPaletteTypeMedianCut);
    if (FAILED(hr)) return hr_error("convert pixels", hr);
    p.source = conv.query<IWICBitmapSource>();
    UINT fw = 0, fh = 0;
    p.source->GetSize(&fw, &fh);
    p.width = static_cast<int>(fw);
    p.height = static_cast<int>(fh);
    return p;
}

Result<std::vector<uint8_t>> copy_pixels(IWICBitmapSource* src, int w, int h) {
    const size_t stride = static_cast<size_t>(w) * 4;
    const size_t size = stride * static_cast<size_t>(h);
    if (size > 0x7FFFFFFFull) return Error{"image too large to decode into memory"};
    std::vector<uint8_t> px;
    try {
        px.resize(size);
    } catch (const std::bad_alloc&) {
        return Error{"out of memory decoding image"};
    }
    HRESULT hr = src->CopyPixels(nullptr, static_cast<UINT>(stride), static_cast<UINT>(size), px.data());
    if (FAILED(hr)) return hr_error("decode pixels", hr);
    return px;
}

} // namespace

Result<ImageInfo> probe(const std::filesystem::path& path) {
    auto f = factory();
    if (!f) return Error{f.error()};
    auto dec = open_decoder(f.value().get(), path);
    if (!dec) return Error{dec.error()};
    wil::com_ptr<IWICBitmapFrameDecode> frame;
    HRESULT hr = dec.value()->GetFrame(0, &frame);
    if (FAILED(hr)) return hr_error("read frame", hr);
    return make_info(dec.value().get(), frame.get());
}

Result<ImageSource> open_source(const std::filesystem::path& path, const DecodeOptions& options) {
    auto f = factory();
    if (!f) return Error{f.error()};
    auto p = build(path, options, f.value().get());
    if (!p) return Error{p.error()};
    ImageSource s;
    s.source =
        std::shared_ptr<IWICBitmapSource>(p->source.detach(), [](IWICBitmapSource* x) { x->Release(); });
    s.info = p->info;
    s.width = p->width;
    s.height = p->height;
    return s;
}

Result<DecodedImage> decode(const std::filesystem::path& path, const DecodeOptions& options) {
    auto f = factory();
    if (!f) return Error{f.error()};
    auto p = build(path, options, f.value().get());
    if (!p) return Error{p.error()};
    auto px = copy_pixels(p->source.get(), p->width, p->height);
    if (!px) return Error{px.error()};
    DecodedImage img;
    img.width = p->width;
    img.height = p->height;
    img.bgra = std::move(px.value());
    img.info = p->info;
    return img;
}

const std::vector<std::wstring>& supported_extensions() {
    // Built once, on the first call that has COM available (a call without COM returns
    // an empty list and does not poison the cache). The returned reference stays valid.
    static std::mutex mu;
    static std::vector<std::wstring> exts;
    static bool built = false;
    std::lock_guard lock(mu);
    if (built) return exts;
    [&] {
        auto f = factory();
        if (!f) return;
        built = true;
        wil::com_ptr<IEnumUnknown> en;
        if (FAILED(f.value()->CreateComponentEnumerator(WICDecoder, WICComponentEnumerateDefault, &en)))
            return;
        wil::com_ptr<IUnknown> unk;
        ULONG got = 0;
        while (en->Next(1, unk.put(), &got) == S_OK && got == 1) {
            auto info = unk.try_query<IWICBitmapDecoderInfo>();
            if (!info) continue;
            UINT n = 0;
            if (FAILED(info->GetFileExtensions(0, nullptr, &n)) || n == 0) continue;
            std::wstring list(n, L'\0');
            if (FAILED(info->GetFileExtensions(n, list.data(), &n))) continue;
            size_t pos = 0;
            while (pos < list.size()) {
                size_t comma = list.find(L',', pos);
                std::wstring e =
                    list.substr(pos, comma == std::wstring::npos ? std::wstring::npos : comma - pos);
                pos = comma == std::wstring::npos ? list.size() : comma + 1;
                std::erase(e, L'\0');
                std::erase(e, L' ');
                if (!e.empty() && e.front() == L'.') e.erase(0, 1);
                for (auto& c : e)
                    c = static_cast<wchar_t>(towlower(c));
                if (!e.empty() && std::find(exts.begin(), exts.end(), e) == exts.end()) exts.push_back(e);
            }
        }
        std::sort(exts.begin(), exts.end());
    }();
    static const std::vector<std::wstring> empty;
    return built ? exts : empty;  // never hand out the vector while it can still change
}

bool is_supported_image(const std::filesystem::path& path) {
    const std::wstring e = extension_of(path.wstring());
    const auto& all = supported_extensions();
    return !e.empty() && std::binary_search(all.begin(), all.end(), e);
}

// ----- AnimationDecoder -------------------------------------------------------------

struct AnimationDecoder::Impl {
    wil::com_ptr<IWICImagingFactory> f;
    wil::com_ptr<IWICBitmapDecoder> dec;
    std::filesystem::path path;
    bool gif = false;
    uint32_t count = 0;
    int loops = 0;
    int canvas_w = 0, canvas_h = 0;
    int max_edge = 0;
    uint32_t next_index = 0;
    std::vector<uint8_t> canvas, saved, out;
    int out_w = 0, out_h = 0;
    // Disposal of the previously drawn frame.
    int prev_disposal = 0;
    int prev_x = 0, prev_y = 0, prev_w = 0, prev_h = 0;
};

AnimationDecoder::AnimationDecoder() : impl_(std::make_unique<Impl>()) {}
AnimationDecoder::~AnimationDecoder() = default;

Status AnimationDecoder::open(const std::filesystem::path& path, int max_edge) {
    impl_ = std::make_unique<Impl>();
    auto f = factory();
    if (!f) return Error{f.error()};
    impl_->f = f.value();
    auto dec = open_decoder(impl_->f.get(), path);
    if (!dec) return Error{dec.error()};
    impl_->dec = dec.value();
    impl_->path = path;
    impl_->max_edge = max_edge;
    UINT n = 0;
    HRESULT hr = impl_->dec->GetFrameCount(&n);
    if (FAILED(hr) || n == 0) return Error{"image has no frames"};
    impl_->count = n;
    impl_->gif = is_gif(impl_->dec.get());
    if (impl_->gif) {
        wil::com_ptr<IWICMetadataQueryReader> r;
        if (SUCCEEDED(impl_->dec->GetMetadataQueryReader(&r))) {
            impl_->canvas_w = static_cast<int>(query_uint(r.get(), L"/logscrdesc/Width").value_or(0));
            impl_->canvas_h = static_cast<int>(query_uint(r.get(), L"/logscrdesc/Height").value_or(0));
            if (auto app = query(r.get(), L"/appext/Application")) {
                bool netscape = app->vt == (VT_UI1 | VT_VECTOR) && app->caub.cElems == 11 &&
                                (std::memcmp(app->caub.pElems, "NETSCAPE2.0", 11) == 0 ||
                                 std::memcmp(app->caub.pElems, "ANIMEXTS1.0", 11) == 0);
                PropVariantClear(&*app);
                if (auto data = netscape ? query(r.get(), L"/appext/Data") : std::nullopt) {
                    if (data->vt == (VT_UI1 | VT_VECTOR) && data->caub.cElems >= 4 &&
                        data->caub.pElems[0] >= 3 && data->caub.pElems[1] == 1)
                        impl_->loops = data->caub.pElems[2] | (data->caub.pElems[3] << 8);
                    PropVariantClear(&*data);
                }
            }
        }
        if (impl_->canvas_w <= 0 || impl_->canvas_h <= 0) {
            wil::com_ptr<IWICBitmapFrameDecode> fr;
            UINT w = 0, h = 0;
            if (SUCCEEDED(impl_->dec->GetFrame(0, &fr))) fr->GetSize(&w, &h);
            impl_->canvas_w = static_cast<int>(w);
            impl_->canvas_h = static_cast<int>(h);
        }
        if (impl_->canvas_w <= 0 || impl_->canvas_h <= 0) return Error{"invalid GIF canvas"};
        if (static_cast<uint64_t>(impl_->canvas_w) * impl_->canvas_h > 100'000'000ull)
            return Error{"GIF canvas too large"};
    }
    rewind();
    return ok_status();
}

uint32_t AnimationDecoder::frame_count() const {
    return impl_->count;
}
int AnimationDecoder::loop_count() const {
    return impl_->loops;
}

void AnimationDecoder::rewind() {
    impl_->next_index = 0;
    impl_->prev_disposal = 0;
    if (impl_->gif) impl_->canvas.assign(static_cast<size_t>(impl_->canvas_w) * impl_->canvas_h * 4, 0);
}

Result<AnimationFrame> AnimationDecoder::next() {
    Impl& m = *impl_;
    if (!m.dec) return Error{"not open"};
    if (m.next_index >= m.count) rewind();
    const uint32_t idx = m.next_index++;

    if (!m.gif) {
        DecodeOptions o;
        o.frame = idx;
        o.max_edge = m.max_edge;
        auto img = decode(m.path, o);
        if (!img) return Error{img.error()};
        m.out = std::move(img->bgra);
        return AnimationFrame{m.out.data(), img->width, img->height, 0, idx};
    }

    // Dispose the previous frame.
    const size_t cstride = static_cast<size_t>(m.canvas_w) * 4;
    if (m.prev_disposal == 2) {
        for (int y = std::max(0, m.prev_y); y < std::min(m.canvas_h, m.prev_y + m.prev_h); ++y) {
            int x0 = std::max(0, m.prev_x), x1 = std::min(m.canvas_w, m.prev_x + m.prev_w);
            if (x1 > x0)
                std::memset(m.canvas.data() + y * cstride + x0 * 4, 0, static_cast<size_t>(x1 - x0) * 4);
        }
    } else if (m.prev_disposal == 3 && m.saved.size() == m.canvas.size()) {
        m.canvas = m.saved;
    }

    wil::com_ptr<IWICBitmapFrameDecode> frame;
    HRESULT hr = m.dec->GetFrame(idx, &frame);
    if (FAILED(hr)) return hr_error("read GIF frame", hr);
    wil::com_ptr<IWICMetadataQueryReader> r;
    frame->GetMetadataQueryReader(&r);
    const int fx = static_cast<int>(query_uint(r.get(), L"/imgdesc/Left").value_or(0));
    const int fy = static_cast<int>(query_uint(r.get(), L"/imgdesc/Top").value_or(0));
    const int disposal = static_cast<int>(query_uint(r.get(), L"/grctlext/Disposal").value_or(0));
    int delay = static_cast<int>(query_uint(r.get(), L"/grctlext/Delay").value_or(10)) * 10;
    if (delay < 20) delay = 100; // browsers treat 0/10 ms as 100 ms

    UINT fw = 0, fh = 0;
    frame->GetSize(&fw, &fh);
    wil::com_ptr<IWICFormatConverter> conv;
    hr = m.f->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr))
        hr = conv->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr,
                              0.0, WICBitmapPaletteTypeMedianCut);
    if (FAILED(hr)) return hr_error("convert GIF frame", hr);
    auto px = copy_pixels(conv.get(), static_cast<int>(fw), static_cast<int>(fh));
    if (!px) return Error{px.error()};

    if (disposal == 3) m.saved = m.canvas;
    const auto& src = px.value();
    for (int y = 0; y < static_cast<int>(fh); ++y) {
        const int cy = fy + y;
        if (cy < 0 || cy >= m.canvas_h) continue;
        for (int x = 0; x < static_cast<int>(fw); ++x) {
            const int cx = fx + x;
            if (cx < 0 || cx >= m.canvas_w) continue;
            const uint8_t* s = src.data() + (static_cast<size_t>(y) * fw + x) * 4;
            if (s[3] == 0) continue; // GIF transparency is binary
            std::memcpy(m.canvas.data() + cy * cstride + static_cast<size_t>(cx) * 4, s, 4);
        }
    }
    m.prev_disposal = disposal;
    m.prev_x = fx;
    m.prev_y = fy;
    m.prev_w = static_cast<int>(fw);
    m.prev_h = static_cast<int>(fh);

    int ow = 0, oh = 0;
    fit_within(m.canvas_w, m.canvas_h, m.max_edge, ow, oh);
    if (ow == m.canvas_w && oh == m.canvas_h) return AnimationFrame{m.canvas.data(), ow, oh, delay, idx};

    wil::com_ptr<IWICBitmap> bmp;
    hr = m.f->CreateBitmapFromMemory(static_cast<UINT>(m.canvas_w), static_cast<UINT>(m.canvas_h),
                                     GUID_WICPixelFormat32bppPBGRA, static_cast<UINT>(cstride),
                                     static_cast<UINT>(m.canvas.size()), m.canvas.data(), &bmp);
    wil::com_ptr<IWICBitmapScaler> scaler;
    if (SUCCEEDED(hr)) hr = m.f->CreateBitmapScaler(&scaler);
    if (SUCCEEDED(hr))
        hr = scaler->Initialize(bmp.get(), static_cast<UINT>(ow), static_cast<UINT>(oh),
                                WICBitmapInterpolationModeFant);
    if (FAILED(hr)) return hr_error("scale GIF frame", hr);
    auto scaled = copy_pixels(scaler.get(), ow, oh);
    if (!scaled) return Error{scaled.error()};
    m.out = std::move(scaled.value());
    return AnimationFrame{m.out.data(), ow, oh, delay, idx};
}

} // namespace dvexo::imageview
