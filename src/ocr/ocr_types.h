#pragma once
// Plain data types shared by the OCR API. No WinRT, no Windows headers.
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dvexo::ocr {

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
};

// Integer pixel rectangle used for region crops.
struct RectI {
    int x = 0, y = 0, w = 0, h = 0;
};

// Non-owning view of a premultiplied BGRA image, top-down (e.g. a captured video
// frame). `stride` is bytes per row and may exceed width * 4.
struct BgraImage {
    int width = 0;
    int height = 0;
    int stride = 0;
    std::span<const uint8_t> pixels;

    [[nodiscard]] bool valid() const {
        return width > 0 && height > 0 && stride >= width * 4 &&
               pixels.size() >= static_cast<size_t>(stride) * static_cast<size_t>(height - 1) +
                                    static_cast<size_t>(width) * 4;
    }
};

// Owning tightly packed BGRA buffer (stride == width * 4).
struct BgraBuffer {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;

    [[nodiscard]] int stride() const { return width * 4; }
    [[nodiscard]] BgraImage view() const { return {width, height, width * 4, pixels}; }
};

struct OcrLine {
    std::wstring text;
    RectF box; // in source-image pixels (region offset already applied)
};

struct OcrResult {
    std::wstring language; // BCP-47 tag of the recognizer actually used, e.g. "en-US"
    std::wstring backend;  // "windows" or "tesseract"
    std::vector<OcrLine> lines;
    // Preferred languages the caller asked for that are not installed (non-fatal when
    // the request allowed falling back to another language).
    std::vector<std::wstring> missing_languages;

    // Lines joined with '\n'.
    [[nodiscard]] std::wstring text() const;
    // Lines joined with single spaces, whitespace runs collapsed, trimmed.
    [[nodiscard]] std::wstring one_line() const;
};

enum class OcrStatus {
    Ok,
    InvalidInput,       // empty image, bad stride, region outside the image
    MissingLanguage,    // none of the requested languages has an installed recognizer
    NoLanguages,        // no OCR language at all is installed
    BackendUnavailable, // Windows OCR could not be activated (e.g. stripped OS)
    Failed,             // recognizer threw / unexpected error
};

// Structured failure detail, filled by OcrService::recognize when it fails.
struct OcrFailure {
    OcrStatus status = OcrStatus::Ok;
    std::vector<std::wstring> requested_languages; // tags that were not available
    std::wstring install_steps;                    // human readable, multi-line
};

} // namespace dvexo::ocr
