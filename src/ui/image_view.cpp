#include "ui/image_view.h"

namespace dvexo::ui {
namespace t = tokens;

ImageView::ImageView(Graphics& g) : g_(g), layer_(std::make_unique<Layer>(g, -10)) { layer_->set_visible(false); }

void ImageView::resize(float w, float h) {
    if (w <= 0 || h <= 0) return;
    w_ = w;
    h_ = h;
    layer_->set_bounds({0, 0, w, h});
    view_.set_viewport({w * g_.scale(), h * g_.scale()});
    draw();
}

void ImageView::set_visible(bool on) {
    layer_->set_visible(on);
    g_.commit();
}

wil::com_ptr<ID2D1Bitmap1> ImageView::make_bitmap(const uint8_t* bgra, int w, int h, int stride) {
    wil::com_ptr<ID2D1Bitmap1> b;
    if (!bgra || w <= 0 || h <= 0) return b;
    const D2D1_BITMAP_PROPERTIES1 p = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    g_.dc()->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(h)}, bgra, stride, p, b.put());
    return b;
}

bool ImageView::set_image(const uint8_t* bgra, int w, int h, int stride, int natural_w, int natural_h) {
    auto b = make_bitmap(bgra, w, h, stride);
    if (!b) return false;
    msg_title_.clear();
    msg_detail_.clear();
    bmp_ = std::move(b);
    bmp_w_ = w;
    natural_w_ = natural_w;
    natural_h_ = natural_h;
    view_.set_mode(imageview::FitMode::Fit);
    view_.set_image({static_cast<double>(natural_w), static_cast<double>(natural_h)});
    draw();
    return true;
}

bool ImageView::replace_pixels(const uint8_t* bgra, int w, int h, int stride) {
    auto b = make_bitmap(bgra, w, h, stride);
    if (!b) return false;
    bmp_ = std::move(b);
    bmp_w_ = w;
    draw();
    return true;
}

void ImageView::clear() {
    bmp_.reset();
    bmp_w_ = 0;
    draw();
}

void ImageView::set_message(std::wstring title, std::wstring detail) {
    msg_title_ = std::move(title);
    msg_detail_ = std::move(detail);
    bmp_.reset();
    bmp_w_ = 0;
    draw();
}

bool ImageView::wants_more_pixels() const {
    return bmp_ && bmp_w_ < natural_w_ && view_.scale() * natural_w_ > bmp_w_ * 1.05;
}

bool ImageView::can_pan() const {
    const auto d = view_.displayed_size();
    return bmp_ && (d.w > w_ * g_.scale() + 1 || d.h > h_ * g_.scale() + 1);
}

void ImageView::set_mode(imageview::FitMode m) {
    view_.set_mode(m);
    draw();
}

void ImageView::toggle_fit(float x, float y) {
    if (view_.mode() == imageview::FitMode::Fit && view_.scale() < 0.999) view_.zoom_to(1.0, px(x, y));
    else if (view_.mode() == imageview::FitMode::Fit) view_.zoom_to(2.0, px(x, y));  // already 100%: go closer
    else view_.set_mode(imageview::FitMode::Fit);
    draw();
}

void ImageView::zoom_step(int direction, float x, float y) {
    view_.zoom_step(direction, px(x, y));
    draw();
}

void ImageView::pan_by(float dx, float dy) {
    view_.pan_by(dx * g_.scale(), dy * g_.scale());
    draw();
}

void ImageView::rotate(int q) {
    view_.rotate(q);
    draw();
}

void ImageView::draw() {
    if (w_ <= 0) return;
    layer_->draw([&](ID2D1DeviceContext* dc) {
        dc->FillRectangle(D2D1::RectF(0, 0, w_, h_), g_.brush(t::color::bg));
        if (!bmp_) {
            float y = h_ / 2 - 24;
            for (const auto* s : {&msg_title_, &msg_detail_}) {
                if (s->empty()) continue;
                const bool title = s == &msg_title_;
                auto l = g_.layout(*s, title ? t::type::title : t::type::body, w_ - 2 * t::size::side_pad, 40.0f,
                                   DWRITE_TEXT_ALIGNMENT_CENTER);
                if (l) dc->DrawTextLayout({t::size::side_pad, y}, l.get(),
                                          g_.brush(title ? t::color::text : t::color::text_muted));
                y += 30;
            }
            return;
        }
        const float s = g_.scale();
        const auto r = view_.dest_rect();
        const float cx = static_cast<float>(r.x + r.w / 2) / s, cy = static_cast<float>(r.y + r.h / 2) / s;
        const float dw = static_cast<float>(natural_w_ * view_.scale()) / s;
        const float dh = static_cast<float>(natural_h_ * view_.scale()) / s;
        D2D1_MATRIX_3X2_F base;
        dc->GetTransform(&base);
        dc->SetTransform(D2D1::Matrix3x2F::Rotation(90.0f * static_cast<float>(view_.quarter_turns()), {cx, cy}) *
                         *D2D1::Matrix3x2F::ReinterpretBaseType(&base));
        // Enlarged a lot: show real pixels. Otherwise smooth scaling.
        const auto mode = view_.scale() >= 4.0 ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                                               : D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC;
        dc->DrawBitmap(bmp_.get(), D2D1::RectF(cx - dw / 2, cy - dh / 2, cx + dw / 2, cy + dh / 2), 1.0f, mode, nullptr);
        dc->SetTransform(base);
    });
    g_.commit();
}

}  // namespace dvexo::ui
