#pragma once
// Test helper: write small images with WIC encoders. Requires COM.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace dvexo::test {

struct Bgra {
    uint8_t b, g, r, a;
};
using PixelFn = std::function<Bgra(int x, int y)>;

struct WriteOptions {
    int orientation = 0; // 0 = no tag
    std::string make, model;
    bool exif_exposure = false; // 1/125 s, f/2.8, ISO 400, 35 mm, DateTimeOriginal
};

enum class Format { Png, Jpeg, Tiff, Bmp, Gif };

// Writes one frame per entry of `frames` (GIF supports many, others use the first).
void write_image(const std::filesystem::path& path, Format fmt, int w, int h,
                 const std::vector<PixelFn>& frames, const WriteOptions& opt = {}, int gif_delay_cs = 20);

// 4 solid quadrants: TL red, TR green, BL blue, BR white.
Bgra quadrant_color(int x, int y, int w, int h);

} // namespace dvexo::test

namespace dvexo::test {
// Fresh empty directory under the test executable's folder (inside the build tree).
std::filesystem::path fresh_dir(const wchar_t* name);
// RAII COM init (MTA) for a test case.
struct ComInit {
    ComInit();
    ~ComInit();
    long hr;
};
} // namespace dvexo::test
