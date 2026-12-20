#include "dupes/dhash.h"

#include <algorithm>
#include <array>

namespace dvexo::dupes {

uint64_t dhash_bgra(const uint8_t* bgra, int width, int height, int stride) {
    if (!bgra || width <= 0 || height <= 0 || stride < width * 4) return 0;
    constexpr int kW = 9;
    constexpr int kH = 8;
    std::array<double, kW * kH> cells{};
    for (int cy = 0; cy < kH; ++cy) {
        // Each cell covers at least one source pixel, even for tiny inputs.
        int y0 = cy * height / kH;
        int y1 = std::max(y0 + 1, (cy + 1) * height / kH);
        for (int cx = 0; cx < kW; ++cx) {
            int x0 = cx * width / kW;
            int x1 = std::max(x0 + 1, (cx + 1) * width / kW);
            uint64_t sum = 0;
            for (int y = y0; y < y1 && y < height; ++y) {
                const uint8_t* row = bgra + static_cast<size_t>(y) * static_cast<size_t>(stride);
                for (int x = x0; x < x1 && x < width; ++x) {
                    const uint8_t* px = row + static_cast<size_t>(x) * 4;
                    // BT.601 luma in 8.8 fixed point.
                    sum += (static_cast<uint32_t>(px[2]) * 77u + static_cast<uint32_t>(px[1]) * 150u +
                            static_cast<uint32_t>(px[0]) * 29u);
                }
            }
            const int n = (std::min(y1, height) - y0) * (std::min(x1, width) - x0);
            cells[static_cast<size_t>(cy * kW + cx)] = n > 0 ? static_cast<double>(sum) / n : 0.0;
        }
    }
    uint64_t h = 0;
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kH; ++x)
            if (cells[static_cast<size_t>(y * kW + x)] > cells[static_cast<size_t>(y * kW + x + 1)])
                h |= uint64_t{1} << (y * 8 + x);
    return h;
}

} // namespace dvexo::dupes
