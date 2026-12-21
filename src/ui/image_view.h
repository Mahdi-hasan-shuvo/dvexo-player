#pragma once
// ImageView: the picture shown by the image viewer, on a layer below the player chrome.
// Zoom, pan and rotation come from imageview::ViewTransform (physical pixels, so 100% means one
// image pixel per screen pixel at any DPI). Pure view: the app decodes files and feeds bitmaps.
#include "imageview/view_math.h"
#include "ui/graphics.h"

#include <cstdint>
#include <memory>
#include <string>

namespace dvexo::ui {

class ImageView {
public:
    explicit ImageView(Graphics& g);

    void resize(float w, float h);  // DIPs
    void set_visible(bool on);

    // New picture. (w, h) is the bitmap; (natural_w, natural_h) the size of the file's image, which
    // is larger when the bitmap was decoded at reduced size for a fast first paint.
    bool set_image(const uint8_t* bgra, int w, int h, int stride, int natural_w, int natural_h);
    // Sharper or next-frame pixels for the same picture: zoom, pan and rotation stay.
    bool replace_pixels(const uint8_t* bgra, int w, int h, int stride);
    void clear();
    void set_message(std::wstring title, std::wstring detail);  // shown instead of a picture; empty = none
    [[nodiscard]] bool has_image() const { return bmp_ != nullptr; }
    // The view shows more detail than the current bitmap has.
    [[nodiscard]] bool wants_more_pixels() const;

    void set_mode(imageview::FitMode m);
    void toggle_fit(float x, float y);  // fit <-> 100% around a point (DIPs)
    void zoom_step(int direction, float x, float y);
    void pan_by(float dx, float dy);
    void rotate(int quarter_turns_cw);
    [[nodiscard]] double scale() const { return view_.scale(); }
    [[nodiscard]] imageview::FitMode mode() const { return view_.mode(); }
    [[nodiscard]] bool can_pan() const;

private:
    wil::com_ptr<ID2D1Bitmap1> make_bitmap(const uint8_t* bgra, int w, int h, int stride);
    void draw();
    [[nodiscard]] imageview::PointF px(float x, float y) const { return {x * g_.scale(), y * g_.scale()}; }

    Graphics& g_;
    std::unique_ptr<Layer> layer_;
    imageview::ViewTransform view_;
    wil::com_ptr<ID2D1Bitmap1> bmp_;
    int bmp_w_ = 0, natural_w_ = 0, natural_h_ = 0;
    float w_ = 0, h_ = 0;
    std::wstring msg_title_, msg_detail_;
};

}  // namespace dvexo::ui
