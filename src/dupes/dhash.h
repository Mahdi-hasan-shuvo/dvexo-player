#pragma once
// dHash: 64-bit "difference hash". The image is reduced to 9x8 grayscale by area
// averaging; bit (row*8 + col) is set when pixel[col] > pixel[col+1] in that row.
// Robust to rescaling, re-encoding and uniform brightness shifts.
#include <bit>
#include <cstdint>

namespace dvexo::dupes {

// `bgra` points at `height` rows of `stride` bytes, 4 bytes per pixel (B,G,R,A).
// Returns 0 for empty input.
uint64_t dhash_bgra(const uint8_t* bgra, int width, int height, int stride);

inline int hamming(uint64_t a, uint64_t b) {
    return std::popcount(a ^ b);
}

} // namespace dvexo::dupes
