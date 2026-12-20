#include "clip/clip_plan.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <system_error>
#include <vector>

namespace dvexo::clip {

Result<CutPlan> plan_cut(const CutRequest& r) {
    if (!std::isfinite(r.in_s) || !std::isfinite(r.out_s)) return Error{"invalid time"};
    if (r.in_s < 0.0) return Error{"in mark is before the start"};
    double out = r.out_s;
    if (r.duration_s > 0.0) {
        if (r.in_s >= r.duration_s) return Error{"in mark is past the end"};
        if (out > r.duration_s) {
            if (out - r.duration_s > 0.5) return Error{"out mark is past the end"};
            out = r.duration_s; // tolerate rounding at the very end
        }
    }
    if (out <= r.in_s) return Error{"out mark must be after the in mark"};
    if (out - r.in_s < kMinClipSeconds) return Error{"clip is too short"};

    CutPlan p;
    p.mode = r.mode;
    p.requested_in_s = r.in_s;
    p.start_s = r.in_s;
    p.end_s = out;
    if (r.mode == CutMode::Reencode) return p;

    if (r.keyframes.empty()) {
        p.keyframes_known = false;
        return p;
    }
    // Latest keyframe at or before in (+1 ms tolerance). The first frame of a stream is
    // always decodable, so with no earlier keyframe the cut starts at 0.
    double best = 0.0;
    bool found = false;
    for (double k : r.keyframes) {
        if (!std::isfinite(k) || k < 0.0) continue;
        if (k <= r.in_s + kTimeEpsilon && (!found || k > best)) {
            best = k;
            found = true;
        }
    }
    p.start_s = found ? std::min(best, r.in_s) : 0.0;
    p.snap_delta_s = r.in_s - p.start_s;
    if (p.snap_delta_s <= kTimeEpsilon) {
        p.snap_delta_s = 0.0;
        p.start_s = r.in_s;
    }
    p.snapped = p.snap_delta_s > 0.0;
    return p;
}

std::wstring file_timestamp(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) seconds = 0;
    auto total = static_cast<long long>(std::floor(seconds));
    return std::format(L"{:02}-{:02}-{:02}", total / 3600, (total / 60) % 60, total % 60);
}

std::wstring display_timestamp(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) seconds = 0;
    auto tenths = static_cast<long long>(std::llround(seconds * 10.0));
    long long t = tenths / 10, d = tenths % 10;
    if (t >= 3600) return std::format(L"{}:{:02}:{:02}.{}", t / 3600, (t / 60) % 60, t % 60, d);
    return std::format(L"{:02}:{:02}.{}", t / 60, t % 60, d);
}

namespace {

// Truncate without splitting a surrogate pair.
std::wstring truncate_utf16(std::wstring s, size_t max_units) {
    if (s.size() <= max_units) return s;
    size_t n = max_units;
    if (n > 0 && s[n - 1] >= 0xD800 && s[n - 1] <= 0xDBFF) --n;
    s.resize(n);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'.'))
        s.pop_back();
    return s;
}

constexpr size_t kMaxComponent = 255;

} // namespace

std::wstring clip_file_name(const std::filesystem::path& source, double in_s, double out_s,
                            std::wstring_view ext) {
    std::wstring stem = source.stem().wstring();
    if (stem.empty()) stem = L"clip";
    std::wstring e = ext.empty() ? source.extension().wstring() : L"." + std::wstring(ext);
    if (e == L".") e.clear();
    const std::wstring tag = L" [" + file_timestamp(in_s) + L" \u2013 " + file_timestamp(out_s) + L"]";
    // Leave room for a " (99)" de-duplication suffix.
    const size_t reserve = tag.size() + e.size() + 5;
    if (reserve < kMaxComponent) stem = truncate_utf16(stem, kMaxComponent - reserve);
    return stem + tag + e;
}

std::filesystem::path unique_output_path(const std::filesystem::path& dir, const std::wstring& name,
                                         const std::function<bool(const std::filesystem::path&)>& exists) {
    auto taken = [&](const std::filesystem::path& p) {
        if (exists) return exists(p);
        std::error_code ec;
        return std::filesystem::exists(p, ec);
    };
    std::filesystem::path first = dir / name;
    if (!taken(first)) return first;
    const std::filesystem::path n(name);
    const std::wstring stem = n.stem().wstring();
    const std::wstring ext = n.extension().wstring();
    for (int i = 2; i < 10000; ++i) {
        auto p = dir / (stem + std::format(L" ({})", i) + ext);
        if (!taken(p)) return p;
    }
    return dir / (stem + L" (copy)" + ext);
}

uint64_t estimate_anim_bytes(AnimFormat format, int width, int height, double fps, double duration_s) {
    // Rough average compressed bytes per pixel per frame for typical video content:
    // GIF (palette + LZW, dithered) ~0.35, lossy animated WebP at q~75 ~0.06. Real numbers
    // vary 3x either way with motion and noise; the UI labels it as an estimate.
    const double bpp = format == AnimFormat::Gif ? 0.35 : 0.06;
    const double frames = std::max(1.0, std::ceil(fps * duration_s));
    return static_cast<uint64_t>(static_cast<double>(width) * height * frames * bpp) + 1024;
}

Result<AnimParams> bound_anim_export(const AnimRequest& r, const AnimLimits& lim) {
    if (r.source_width <= 0 || r.source_height <= 0) return Error{"unknown video size"};
    if (!(r.end_s > r.start_s) || r.start_s < 0) return Error{"invalid range"};
    AnimParams p;
    p.start_s = r.start_s;
    p.duration_s = r.end_s - r.start_s;
    if (p.duration_s > lim.max_duration_s) {
        p.duration_s = lim.max_duration_s;
        p.duration_limited = true;
    }
    if (p.duration_s < kMinClipSeconds) return Error{"clip is too short"};

    const double src_fps = r.source_fps > 0 ? r.source_fps : 30.0;
    const double max_fps =
        std::min(src_fps, r.format == AnimFormat::Gif ? lim.max_fps_gif : lim.max_fps_webp);
    double fps = r.fps > 0 ? r.fps : max_fps;
    if (fps > max_fps) {
        fps = max_fps;
        p.fps_limited = true;
    }
    int width = r.width > 0 ? std::min(r.width, r.source_width) : r.source_width;
    if (width > lim.max_width) {
        width = lim.max_width;
        p.width_limited = true;
    }
    const double aspect = static_cast<double>(r.source_height) / r.source_width;
    auto height_for = [&](int w) { return std::max(2, static_cast<int>(std::lround(w * aspect / 2.0)) * 2); };
    width = std::max(2, width / 2 * 2);

    // Shrink width first (down to min_width), then fps, until the estimate fits.
    for (int guard = 0; guard < 64; ++guard) {
        uint64_t est = estimate_anim_bytes(r.format, width, height_for(width), fps, p.duration_s);
        if (est <= lim.max_bytes) break;
        p.size_limited = true;
        const int min_w = std::min(lim.min_width, width);
        if (width > min_w) {
            double ratio = std::sqrt(static_cast<double>(lim.max_bytes) / static_cast<double>(est));
            int nw = static_cast<int>(width * std::max(0.5, std::min(0.95, ratio)));
            width = std::max(min_w, nw / 2 * 2);
        } else if (fps > lim.min_fps) {
            fps = std::max(lim.min_fps, fps * 0.75);
        } else {
            // Still too big at minimum quality: shorten the clip as the last resort.
            double fit = p.duration_s * static_cast<double>(lim.max_bytes) / static_cast<double>(est);
            if (fit < kMinClipSeconds) return Error{"clip cannot fit the size limit"};
            p.duration_s = fit;
            p.duration_limited = true;
        }
    }
    p.width = width;
    p.height = height_for(width);
    p.fps = fps;
    p.estimated_bytes = estimate_anim_bytes(r.format, p.width, p.height, p.fps, p.duration_s);
    return p;
}

} // namespace dvexo::clip
