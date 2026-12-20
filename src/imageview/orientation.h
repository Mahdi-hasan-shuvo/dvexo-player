#pragma once
// EXIF orientation (tag 274, values 1..8) as rotation + mirror. Pure.
namespace dvexo::imageview {

struct OrientationTransform {
    int quarter_turns_cw = 0;     // 0..3, applied first
    bool flip_horizontal = false; // applied after the rotation
    [[nodiscard]] bool swaps_axes() const { return quarter_turns_cw % 2 == 1; }
};

// Invalid values (0, >8) map to identity.
OrientationTransform orientation_transform(int exif_orientation);

// Maps a pixel of the stored (raw) image to its displayed position. Used by tests.
void apply_orientation(int exif_orientation, int raw_w, int raw_h, int x, int y, int& out_x, int& out_y);

} // namespace dvexo::imageview
