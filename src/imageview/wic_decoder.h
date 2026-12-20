#pragma once
// WIC-based still-image decoding. Requires COM on the calling thread (any
// apartment; the WIC factory is free-threaded). Decoders for HEIC/AVIF/WebP/JXR are
// whatever the system has installed (Store codec extensions).
#include "common/result.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct IWICBitmapSource;
struct IWICImagingFactory;

namespace dvexo::imageview {

struct ImageInfo {
    int raw_width = 0; // pixels as stored in the file (frame 0)
    int raw_height = 0;
    int width = 0; // after EXIF orientation
    int height = 0;
    int orientation = 1; // EXIF 1..8
    uint32_t frame_count = 1;
    bool animated = false;   // GIF with more than one frame
    std::wstring container;  // decoder friendly name, e.g. "JPEG Decoder"
    std::wstring mime_types; // e.g. "image/jpeg"
};

struct DecodeOptions {
    int max_edge = 0;                      // longest output side; 0 = full size. Never upscales.
    uint32_t frame = 0;                    // frame/page index
    bool apply_orientation = true;         // rotate/mirror pixels per EXIF
    bool allow_embedded_thumbnail = false; // use an embedded thumbnail if >= max_edge
};

// Premultiplied BGRA, top-down, stride = width * 4.
struct DecodedImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> bgra;
    ImageInfo info;
    [[nodiscard]] int stride() const { return width * 4; }
};

// Lazy WIC pipeline (scaler -> orientation -> PBGRA converter) for the Direct2D view:
// ID2D1DeviceContext::CreateBitmapFromWicBitmap(source) decodes straight into the GPU
// upload, with no extra copy. Released with the holder.
struct ImageSource {
    std::shared_ptr<IWICBitmapSource> source; // AddRef'd; deleter calls Release
    ImageInfo info;
    int width = 0; // output size of `source`
    int height = 0;
};

Result<ImageInfo> probe(const std::filesystem::path& path);
Result<ImageSource> open_source(const std::filesystem::path& path, const DecodeOptions& options = {});
Result<DecodedImage> decode(const std::filesystem::path& path, const DecodeOptions& options = {});
inline Result<DecodedImage> decode(const std::filesystem::path& path, int max_edge) {
    DecodeOptions o;
    o.max_edge = max_edge;
    return decode(path, o);
}

// Lowercase extensions without dot from every installed WIC decoder ("jpg", "heic", ...).
// Built once per process.
const std::vector<std::wstring>& supported_extensions();
bool is_supported_image(const std::filesystem::path& path);

// Output size for a source of w x h fitted into max_edge (0 = unchanged). Pure.
void fit_within(int w, int h, int max_edge, int& out_w, int& out_h);

// ----- Animation (GIF) -------------------------------------------------------------

struct AnimationFrame {
    const uint8_t* bgra = nullptr; // canvas, valid until the next call to next()
    int width = 0;
    int height = 0;
    int delay_ms = 100;
    uint32_t index = 0;
};

// Composites GIF frames (offsets, transparency, disposal) onto a canvas one frame at
// a time, so memory stays at ~2 canvases regardless of frame count. Loops forever.
// Non-GIF multi-frame files (TIFF pages) are returned as independent frames.
class AnimationDecoder {
public:
    AnimationDecoder();
    ~AnimationDecoder();
    AnimationDecoder(const AnimationDecoder&) = delete;
    AnimationDecoder& operator=(const AnimationDecoder&) = delete;

    Status open(const std::filesystem::path& path, int max_edge = 0);
    [[nodiscard]] uint32_t frame_count() const;
    [[nodiscard]] int loop_count() const; // 0 = forever
    Result<AnimationFrame> next();
    void rewind();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dvexo::imageview
