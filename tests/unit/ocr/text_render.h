#pragma once
// Test helper: rasterize text with Direct2D/DirectWrite into a premultiplied BGRA buffer
// (black text on white). Requires COM on the calling thread.
#include "ocr/ocr_types.h"

#include <filesystem>
#include <string>

namespace dvexo::test {

struct TextRenderOptions {
    int width = 1000;
    int height = 200;
    float font_px = 64.0f;
    std::wstring family = L"Segoe UI";
    std::filesystem::path font_file; // optional: load the family from this file
    float x = 20, y = 20;
};

ocr::BgraBuffer render_text(const std::wstring& text, const TextRenderOptions& opt);

// Number of pixels darker than mid-grey.
int count_dark_pixels(const ocr::BgraBuffer& b);

} // namespace dvexo::test
