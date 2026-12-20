#include "imageview/view_math.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace dvexo::imageview {

namespace {
constexpr std::array<double, 23> kLevels{0.05, 0.0625, 0.08, 0.1,  0.125, 0.167, 0.25, 0.333,
                                         0.5,  0.667,  0.75, 1.0,  1.25,  1.5,   2.0,  3.0,
                                         4.0,  6.0,    8.0,  12.0, 16.0,  32.0,  64.0};
}

std::span<const double> zoom_levels() {
    return kLevels;
}

double step_zoom(double current, int direction) {
    constexpr double eps = 1e-6;
    if (direction > 0) {
        for (double l : kLevels)
            if (l > current * (1 + eps)) return l;
        return kLevels.back();
    }
    for (auto it = kLevels.rbegin(); it != kLevels.rend(); ++it)
        if (*it < current * (1 - eps)) return *it;
    return kLevels.front();
}

SizeF rotated_size(SizeF s, int q) {
    return ((q % 2) + 2) % 2 ? SizeF{s.h, s.w} : s;
}

double fit_scale(FitMode mode, SizeF img, SizeF vp, bool upscale_small) {
    if (img.w <= 0 || img.h <= 0 || vp.w <= 0 || vp.h <= 0) return 1.0;
    const double sx = vp.w / img.w, sy = vp.h / img.h;
    double s = 1.0;
    switch (mode) {
    case FitMode::Fit:
        s = std::min(sx, sy);
        if (!upscale_small) s = std::min(s, 1.0);
        break;
    case FitMode::Fill:
        s = std::max(sx, sy);
        break;
    case FitMode::FitWidth:
        s = sx;
        if (!upscale_small) s = std::min(s, 1.0);
        break;
    case FitMode::Actual:
    case FitMode::Free:
        s = 1.0;
        break;
    }
    return std::clamp(s, kMinScale, kMaxScale);
}

void ViewTransform::set_image(SizeF size) {
    image_ = size;
    quarter_turns_ = 0;
    if (mode_ == FitMode::Free) mode_ = FitMode::Fit;
    apply_mode();
}

void ViewTransform::set_viewport(SizeF size) {
    viewport_ = size;
    if (mode_ == FitMode::Free)
        clamp_pan();
    else
        apply_mode();
}

void ViewTransform::set_mode(FitMode mode) {
    mode_ = mode;
    apply_mode();
}

void ViewTransform::set_upscale_small(bool on) {
    upscale_small_ = on;
    if (mode_ != FitMode::Free) apply_mode();
}

void ViewTransform::rotate(int q) {
    quarter_turns_ = (((quarter_turns_ + q) % 4) + 4) % 4;
    if (mode_ == FitMode::Free) {
        // Rotate the pan offset with the image so the same content stays centred.
        for (int i = 0; i < ((q % 4) + 4) % 4; ++i)
            pan_ = {-pan_.y, pan_.x};
        clamp_pan();
    } else {
        apply_mode();
    }
}

void ViewTransform::zoom_to(double scale, PointF anchor) {
    scale = std::clamp(scale, kMinScale, kMaxScale);
    const PointF c{viewport_.w / 2, viewport_.h / 2};
    // Image point under the anchor stays put: (anchor - c - pan) / s is invariant.
    const double k = scale / scale_;
    pan_.x = (anchor.x - c.x) - (anchor.x - c.x - pan_.x) * k;
    pan_.y = (anchor.y - c.y) - (anchor.y - c.y - pan_.y) * k;
    scale_ = scale;
    mode_ = FitMode::Free;
    clamp_pan();
}

void ViewTransform::zoom_step(int direction, PointF anchor) {
    zoom_to(step_zoom(scale_, direction), anchor);
}

void ViewTransform::pan_by(double dx, double dy) {
    pan_.x += dx;
    pan_.y += dy;
    clamp_pan();
}

SizeF ViewTransform::displayed_size() const {
    SizeF r = rotated_size(image_, quarter_turns_);
    return {r.w * scale_, r.h * scale_};
}

RectD ViewTransform::dest_rect() const {
    SizeF d = displayed_size();
    return {viewport_.w / 2 + pan_.x - d.w / 2, viewport_.h / 2 + pan_.y - d.h / 2, d.w, d.h};
}

PointF ViewTransform::to_image(PointF p) const {
    RectD r = dest_rect();
    return {(p.x - r.x) / scale_, (p.y - r.y) / scale_};
}

void ViewTransform::apply_mode() {
    scale_ = fit_scale(mode_, rotated_size(image_, quarter_turns_), viewport_, upscale_small_);
    pan_ = {};
    if (mode_ == FitMode::FitWidth) {
        // Start at the top of a tall image.
        const double over = displayed_size().h - viewport_.h;
        if (over > 0) pan_.y = over / 2;
    }
    clamp_pan();
}

void ViewTransform::clamp_pan() {
    const SizeF d = displayed_size();
    auto clamp_axis = [](double pan, double content, double view) {
        if (content <= view) return 0.0; // centred when it fits
        const double lim = (content - view) / 2;
        return std::clamp(pan, -lim, lim);
    };
    pan_.x = clamp_axis(pan_.x, d.w, viewport_.w);
    pan_.y = clamp_axis(pan_.y, d.h, viewport_.h);
}

} // namespace dvexo::imageview
