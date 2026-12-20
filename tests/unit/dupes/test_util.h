#pragma once
// Helpers for dupes tests: a private temp folder (deleted afterwards) and synthetic images.
#include "dupes/frame_source.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include <windows.h>

namespace dvexo::test {

class TempDir {
public:
    TempDir() {
        std::random_device rd;
        path_ = std::filesystem::temp_directory_path() / (L"dvexo_dupes_test_" + std::to_wstring(rd()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        // Only ever removes the folder this object created.
        std::filesystem::remove_all(L"\\\\?\\" + path_.wstring(), ec);
    }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

inline void write_file(const std::filesystem::path& p, const std::string& bytes) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

// Long-path aware variant (std::ofstream may not accept > MAX_PATH).
inline bool write_file_win32(const std::wstring& p, const std::string& bytes) {
    HANDLE h =
        CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    BOOL ok = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &w, nullptr);
    CloseHandle(h);
    return ok && w == bytes.size();
}

inline std::string random_bytes(size_t n, uint32_t seed) {
    std::mt19937 rng(seed);
    std::string s(n, '\0');
    for (auto& c : s)
        c = static_cast<char>(rng() & 0xFF);
    return s;
}

// Deterministic "photo-like" image: smooth blobs whose layout depends on `seed`.
inline dupes::BgraImage synth_image(int w, int h, uint32_t seed, int brightness = 0) {
    dupes::BgraImage img;
    img.width = w;
    img.height = h;
    img.stride = w * 4;
    img.pixels.resize(static_cast<size_t>(img.stride) * h);
    std::mt19937 rng(seed);
    struct Blob {
        double x, y, r, v;
    };
    std::vector<Blob> blobs;
    for (int i = 0; i < 6; ++i) {
        blobs.push_back({std::uniform_real_distribution<double>(0, 1)(rng),
                         std::uniform_real_distribution<double>(0, 1)(rng),
                         std::uniform_real_distribution<double>(0.08, 0.35)(rng),
                         std::uniform_real_distribution<double>(-120, 120)(rng)});
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double fx = (x + 0.5) / w, fy = (y + 0.5) / h;
            double v = 128;
            for (const auto& b : blobs) {
                const double dx = fx - b.x, dy = fy - b.y;
                const double d2 = (dx * dx + dy * dy) / (b.r * b.r);
                v += b.v * std::exp(-d2);
            }
            v += brightness;
            const auto c = static_cast<uint8_t>(std::clamp(v, 0.0, 255.0));
            uint8_t* px = &img.pixels[static_cast<size_t>(y) * img.stride + static_cast<size_t>(x) * 4];
            px[0] = c;
            px[1] = static_cast<uint8_t>(std::clamp(v * 0.9, 0.0, 255.0));
            px[2] = static_cast<uint8_t>(std::clamp(v * 1.1, 0.0, 255.0));
            px[3] = 255;
        }
    return img;
}

// Box-filter resize (what a decoder at another resolution roughly produces).
inline dupes::BgraImage resize(const dupes::BgraImage& src, int w, int h) {
    dupes::BgraImage out;
    out.width = w;
    out.height = h;
    out.stride = w * 4;
    out.pixels.resize(static_cast<size_t>(out.stride) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int x0 = x * src.width / w, x1 = std::max(x0 + 1, (x + 1) * src.width / w);
            int y0 = y * src.height / h, y1 = std::max(y0 + 1, (y + 1) * src.height / h);
            for (int c = 0; c < 4; ++c) {
                int sum = 0, n = 0;
                for (int yy = y0; yy < y1; ++yy)
                    for (int xx = x0; xx < x1; ++xx, ++n)
                        sum += src.pixels[static_cast<size_t>(yy) * src.stride + static_cast<size_t>(xx) * 4 +
                                          c];
                out.pixels[static_cast<size_t>(y) * out.stride + static_cast<size_t>(x) * 4 + c] =
                    static_cast<uint8_t>(sum / n);
            }
        }
    return out;
}

} // namespace dvexo::test
