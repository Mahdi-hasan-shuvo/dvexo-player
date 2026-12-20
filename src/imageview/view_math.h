#pragma once
// Pure view math for the image viewer: fit modes, zoom steps, zoom-around-cursor,
// pan clamping, 90 degree rotation. Coordinates are viewport pixels (DIPs); the
// image is drawn centred at viewport_centre + pan, scaled by `scale`.
#include <span>

namespace dvexo::imageview {

struct SizeF {
    double w = 0, h = 0;
};
struct PointF {
    double x = 0, y = 0;
};
struct RectD {
    double x = 0, y = 0, w = 0, h = 0;
};

enum class FitMode {
    Fit,      // whole image visible; small images are not upscaled unless allowed
    Fill,     // cover the viewport (crops)
    Actual,   // 1:1
    FitWidth, // width fills the viewport, scroll vertically
    Free,     // user zoomed/panned manually
};

// The zoom ladder used by zoom in/out.
std::span<const double> zoom_levels();
inline constexpr double kMinScale = 0.01;
inline constexpr double kMaxScale = 64.0;

// Next ladder step above (direction > 0) or below the current scale.
double step_zoom(double current, int direction);

SizeF rotated_size(SizeF image, int quarter_turns);
double fit_scale(FitMode mode, SizeF image_rotated, SizeF viewport, bool upscale_small);

class ViewTransform {
public:
    void set_image(SizeF size);    // resets rotation and applies the current mode
    void set_viewport(SizeF size); // keeps the mode; Free keeps scale, re-clamps pan
    void set_mode(FitMode mode);
    void set_upscale_small(bool on);

    void rotate(int quarter_turns_cw); // +1 cw, -1 ccw; re-applies a fit mode
    // Zoom keeping the image point under `anchor` (viewport coords) fixed.
    void zoom_to(double scale, PointF anchor);
    void zoom_step(int direction, PointF anchor);
    void pan_by(double dx, double dy);

    [[nodiscard]] FitMode mode() const { return mode_; }
    [[nodiscard]] double scale() const { return scale_; }
    [[nodiscard]] int quarter_turns() const { return quarter_turns_; }
    [[nodiscard]] PointF pan() const { return pan_; }
    [[nodiscard]] SizeF displayed_size() const; // rotated image size * scale
    [[nodiscard]] RectD dest_rect() const;      // where the (rotated) image lands
    // Viewport point -> rotated-image pixel coordinates.
    [[nodiscard]] PointF to_image(PointF viewport_pt) const;

private:
    void apply_mode();
    void clamp_pan();

    SizeF image_{};
    SizeF viewport_{};
    FitMode mode_ = FitMode::Fit;
    bool upscale_small_ = false;
    int quarter_turns_ = 0;
    double scale_ = 1.0;
    PointF pan_{}; // offset of the image centre from the viewport centre
};

} // namespace dvexo::imageview
