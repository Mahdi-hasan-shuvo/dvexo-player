#include "imageview/orientation.h"

namespace dvexo::imageview {

OrientationTransform orientation_transform(int o) {
    switch (o) {
    case 2:
        return {0, true}; // mirror horizontal
    case 3:
        return {2, false}; // rotate 180
    case 4:
        return {2, true}; // mirror vertical = rotate 180 + mirror horizontal
    case 5:
        return {1, true}; // transpose = rotate 90 cw + mirror horizontal
    case 6:
        return {1, false}; // rotate 90 cw
    case 7:
        return {3, true}; // transverse = rotate 270 cw + mirror horizontal
    case 8:
        return {3, false}; // rotate 270 cw
    default:
        return {0, false};
    }
}

void apply_orientation(int o, int w, int h, int x, int y, int& ox, int& oy) {
    auto t = orientation_transform(o);
    int cw = w, ch = h, cx = x, cy = y;
    for (int i = 0; i < t.quarter_turns_cw; ++i) {
        // rotate 90 cw: (x, y) in (cw x ch) -> (ch - 1 - y, x) in (ch x cw)
        int nx = ch - 1 - cy, ny = cx;
        cx = nx;
        cy = ny;
        int tmp = cw;
        cw = ch;
        ch = tmp;
    }
    if (t.flip_horizontal) cx = cw - 1 - cx;
    ox = cx;
    oy = cy;
}

} // namespace dvexo::imageview
