#include "ocr/ocr_image.h"

#include <algorithm>
#include <cmath>

namespace dvexo::ocr {

double ocr_scale_factor(int w, int h, const ScalePolicy& policy) {
    if (w <= 0 || h <= 0) return 1.0;
    const int long_side = std::max(w, h);
    const int short_side = std::min(w, h);
    const double fit = static_cast<double>(policy.max_dimension) / long_side;
    if (fit < 1.0) return fit; // must shrink to fit the recognizer
    double up = 1.0;
    if (short_side < policy.min_short_side)
        up = std::min(policy.max_upscale, static_cast<double>(policy.min_short_side) / short_side);
    return std::min(up, fit);
}

int ocr_padding(int w, int h, const ScalePolicy& policy) {
    const int p = static_cast<int>(std::lround(std::min(w, h) * policy.pad_fraction));
    return std::clamp(p, policy.min_pad, policy.max_pad);
}

std::optional<RectI> clamp_region(const RectI& r, int width, int height) {
    const int x0 = std::clamp(r.x, 0, width);
    const int y0 = std::clamp(r.y, 0, height);
    const int x1 = std::clamp(r.x + std::max(r.w, 0), 0, width);
    const int y1 = std::clamp(r.y + std::max(r.h, 0), 0, height);
    if (x1 <= x0 || y1 <= y0) return std::nullopt;
    return RectI{x0, y0, x1 - x0, y1 - y0};
}

namespace {

BgraBuffer pad_edges(const BgraBuffer& in, int pad) {
    if (pad <= 0) return in;
    BgraBuffer out;
    out.width = in.width + 2 * pad;
    out.height = in.height + 2 * pad;
    out.pixels.resize(static_cast<size_t>(out.width) * out.height * 4);
    for (int y = 0; y < out.height; ++y) {
        const int sy = std::clamp(y - pad, 0, in.height - 1);
        const uint8_t* src = in.pixels.data() + static_cast<size_t>(sy) * in.width * 4;
        uint8_t* dst = out.pixels.data() + static_cast<size_t>(y) * out.width * 4;
        for (int x = 0; x < pad; ++x)
            std::copy_n(src, 4, dst + x * 4);
        std::copy_n(src, static_cast<size_t>(in.width) * 4, dst + static_cast<size_t>(pad) * 4);
        const uint8_t* last = src + static_cast<size_t>(in.width - 1) * 4;
        for (int x = pad + in.width; x < out.width; ++x)
            std::copy_n(last, 4, dst + static_cast<size_t>(x) * 4);
    }
    return out;
}

Result<BgraBuffer> crop_scale(const BgraImage& image, std::optional<RectI> region, double scale);

} // namespace

Result<BgraBuffer> prepare_for_ocr(const BgraImage& image, std::optional<RectI> region, double scale,
                                   int pad) {
    auto r = crop_scale(image, region, scale);
    if (!r || pad <= 0) return r;
    return pad_edges(r.value(), pad);
}

namespace {

Result<BgraBuffer> crop_scale(const BgraImage& image, std::optional<RectI> region, double scale) {
    if (!image.valid()) return Error{"invalid BGRA image"};
    RectI src{0, 0, image.width, image.height};
    if (region) {
        auto c = clamp_region(*region, image.width, image.height);
        if (!c) return Error{"region is outside the image"};
        src = *c;
    }
    if (!(scale > 0.0)) return Error{"invalid scale"};
    BgraBuffer out;
    out.width = std::max(1, static_cast<int>(std::lround(src.w * scale)));
    out.height = std::max(1, static_cast<int>(std::lround(src.h * scale)));
    out.pixels.resize(static_cast<size_t>(out.width) * out.height * 4);

    const uint8_t* base = image.pixels.data();
    const size_t stride = static_cast<size_t>(image.stride);
    if (out.width == src.w && out.height == src.h) {
        for (int y = 0; y < src.h; ++y)
            std::copy_n(base + (src.y + y) * stride + static_cast<size_t>(src.x) * 4,
                        static_cast<size_t>(src.w) * 4,
                        out.pixels.data() + static_cast<size_t>(y) * out.width * 4);
        return out;
    }
    // Bilinear sample at pixel centres. Good enough for both up- and moderate downscaling
    // of text; large downscales (only past MaxImageDimension) are rare.
    const double sx = static_cast<double>(src.w) / out.width;
    const double sy = static_cast<double>(src.h) / out.height;
    for (int y = 0; y < out.height; ++y) {
        double fy = std::clamp((y + 0.5) * sy - 0.5, 0.0, static_cast<double>(src.h - 1));
        int y0 = static_cast<int>(fy);
        int y1 = std::min(y0 + 1, src.h - 1);
        double wy = fy - y0;
        const uint8_t* r0 = base + (src.y + y0) * stride;
        const uint8_t* r1 = base + (src.y + y1) * stride;
        uint8_t* dst = out.pixels.data() + static_cast<size_t>(y) * out.width * 4;
        for (int x = 0; x < out.width; ++x) {
            double fx = std::clamp((x + 0.5) * sx - 0.5, 0.0, static_cast<double>(src.w - 1));
            int x0 = static_cast<int>(fx);
            int x1 = std::min(x0 + 1, src.w - 1);
            double wx = fx - x0;
            const uint8_t* p00 = r0 + static_cast<size_t>(src.x + x0) * 4;
            const uint8_t* p01 = r0 + static_cast<size_t>(src.x + x1) * 4;
            const uint8_t* p10 = r1 + static_cast<size_t>(src.x + x0) * 4;
            const uint8_t* p11 = r1 + static_cast<size_t>(src.x + x1) * 4;
            for (int c = 0; c < 4; ++c) {
                double top = p00[c] + (p01[c] - p00[c]) * wx;
                double bot = p10[c] + (p11[c] - p10[c]) * wx;
                dst[x * 4 + c] = static_cast<uint8_t>(std::lround(top + (bot - top) * wy));
            }
        }
    }
    return out;
}

} // namespace
} // namespace dvexo::ocr
