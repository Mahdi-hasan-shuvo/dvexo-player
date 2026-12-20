#include "imageview/orientation.h"
#include "imageview/view_math.h"

#include <doctest/doctest.h>

using namespace dvexo::imageview;

TEST_CASE("fit scale per mode") {
    SizeF img{4000, 3000}, vp{1000, 1000};
    CHECK(fit_scale(FitMode::Fit, img, vp, false) == doctest::Approx(0.25));
    CHECK(fit_scale(FitMode::Fill, img, vp, false) == doctest::Approx(1.0 / 3));
    CHECK(fit_scale(FitMode::FitWidth, img, vp, false) == doctest::Approx(0.25));
    CHECK(fit_scale(FitMode::Actual, img, vp, false) == doctest::Approx(1.0));
    SizeF tiny{100, 50};
    CHECK(fit_scale(FitMode::Fit, tiny, vp, false) == doctest::Approx(1.0)); // no upscale
    CHECK(fit_scale(FitMode::Fit, tiny, vp, true) == doctest::Approx(10.0));
}

TEST_CASE("zoom ladder") {
    CHECK(step_zoom(1.0, +1) == doctest::Approx(1.25));
    CHECK(step_zoom(1.0, -1) == doctest::Approx(0.75));
    CHECK(step_zoom(1.1, +1) == doctest::Approx(1.25));
    CHECK(step_zoom(1.1, -1) == doctest::Approx(1.0));
    CHECK(step_zoom(64.0, +1) == doctest::Approx(64.0));
    CHECK(step_zoom(0.05, -1) == doctest::Approx(0.05));
}

TEST_CASE("fit centres the image; pan is clamped") {
    ViewTransform v;
    v.set_viewport({1000, 800});
    v.set_image({2000, 1000});
    CHECK(v.scale() == doctest::Approx(0.5));
    RectD r = v.dest_rect();
    CHECK(r.x == doctest::Approx(0));
    CHECK(r.y == doctest::Approx(150));
    CHECK(r.w == doctest::Approx(1000));
    v.pan_by(500, 500); // fits: stays centred
    CHECK(v.pan().x == doctest::Approx(0));
    CHECK(v.pan().y == doctest::Approx(0));
}

TEST_CASE("zoom around cursor keeps the point under the cursor") {
    ViewTransform v;
    v.set_viewport({1000, 800});
    v.set_image({2000, 1000});
    PointF cursor{800, 300};
    PointF before = v.to_image(cursor);
    v.zoom_to(2.0, cursor);
    CHECK(v.mode() == FitMode::Free);
    PointF after = v.to_image(cursor);
    CHECK(after.x == doctest::Approx(before.x));
    CHECK(after.y == doctest::Approx(before.y));
    // Pan clamped: cannot drag the image edge past the viewport edge.
    v.pan_by(1e6, 0);
    CHECK(v.dest_rect().x == doctest::Approx(0));
    v.pan_by(-1e6, 0);
    CHECK(v.dest_rect().x + v.dest_rect().w == doctest::Approx(1000));
}

TEST_CASE("1:1 and fit-width") {
    ViewTransform v;
    v.set_viewport({1000, 800});
    v.set_image({500, 3000});
    v.set_mode(FitMode::Actual);
    CHECK(v.scale() == 1.0);
    v.set_mode(FitMode::FitWidth);
    CHECK(v.scale() == doctest::Approx(1.0)); // no upscale by default
    v.set_upscale_small(true);
    CHECK(v.scale() == doctest::Approx(2.0));
    CHECK(v.dest_rect().y == doctest::Approx(0)); // starts at the top
}

TEST_CASE("rotation swaps dimensions and refits") {
    ViewTransform v;
    v.set_viewport({1000, 1000});
    v.set_image({2000, 1000});
    CHECK(v.scale() == doctest::Approx(0.5));
    v.rotate(+1);
    CHECK(v.quarter_turns() == 1);
    CHECK(v.displayed_size().w == doctest::Approx(500));
    CHECK(v.displayed_size().h == doctest::Approx(1000));
    v.rotate(-2);
    CHECK(v.quarter_turns() == 3);
    v.rotate(+1);
    CHECK(v.quarter_turns() == 0);
    CHECK(rotated_size({3, 7}, 3).w == 7);
}

TEST_CASE("viewport resize keeps fit mode") {
    ViewTransform v;
    v.set_viewport({1000, 1000});
    v.set_image({2000, 2000});
    v.set_viewport({500, 500});
    CHECK(v.scale() == doctest::Approx(0.25));
}

TEST_CASE("EXIF orientation mapping") {
    int x = 0, y = 0;
    // 3x2 image, pixel (0,0) top-left.
    apply_orientation(1, 3, 2, 0, 0, x, y);
    CHECK((x == 0 && y == 0));
    apply_orientation(6, 3, 2, 0, 0, x, y); // rotate 90 cw: top-left -> top-right of 2x3
    CHECK((x == 1 && y == 0));
    apply_orientation(8, 3, 2, 0, 0, x, y); // rotate 270 cw: -> bottom-left
    CHECK((x == 0 && y == 2));
    apply_orientation(3, 3, 2, 0, 0, x, y);
    CHECK((x == 2 && y == 1));
    apply_orientation(2, 3, 2, 0, 0, x, y);
    CHECK((x == 2 && y == 0));
    apply_orientation(4, 3, 2, 0, 0, x, y);
    CHECK((x == 0 && y == 1));
    apply_orientation(5, 3, 2, 2, 1, x, y); // transpose: (x,y) -> (y,x)
    CHECK((x == 1 && y == 2));
    apply_orientation(7, 3, 2, 0, 0, x, y); // transverse: (x,y) -> (h-1-y, w-1-x)
    CHECK((x == 1 && y == 2));
    CHECK(orientation_transform(6).swaps_axes());
    CHECK_FALSE(orientation_transform(0).swaps_axes());
}
