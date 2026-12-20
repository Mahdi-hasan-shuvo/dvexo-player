#pragma once
// Pure image preparation for OCR: crop a region and rescale so text lands in a
// size range the recognizer handles well. No Windows dependencies.
#include "common/result.h"
#include "ocr/ocr_types.h"

#include <optional>

namespace dvexo::ocr {

struct ScalePolicy {
    int max_dimension = 10000; // OcrEngine::MaxImageDimension on current Windows
    // Defaults were chosen by a sweep over 90 crops of 40 px text plus 15 tiny-text
    // images (9-20 px) on Windows 11 26300 en-US: 90/90 and 15/15 recognized. With the
    // previous 360 px / 10% padding: 71/90 and 14/15. See tests/unit/ocr/test_ocr.cpp.
    int min_short_side = 120; // upscale crops whose short side is below this
    double max_upscale = 4.0; // never upscale more than this
    // Border added around the (scaled) crop by replicating edge pixels. Windows OCR often
    // misses text in tight crops; a generous border makes it reliable.
    int min_pad = 8;
    int max_pad = 400;
    double pad_fraction = 0.5; // of the scaled short side
};

// Padding in pixels for a scaled crop of w x h.
int ocr_padding(int w, int h, const ScalePolicy& policy);

// Scale factor to apply to a w x h image under `policy` (1.0 = unchanged).
double ocr_scale_factor(int w, int h, const ScalePolicy& policy);

// Clamp `region` to the image. Returns nullopt when the intersection is empty.
std::optional<RectI> clamp_region(const RectI& region, int width, int height);

// Crop (optional), bilinear-resample to `scale`, then add `pad` pixels of replicated
// edge on every side. The output is tightly packed. A point (x, y) of the output maps
// back to ((x - pad) / scale + region.x, (y - pad) / scale + region.y).
Result<BgraBuffer> prepare_for_ocr(const BgraImage& image, std::optional<RectI> region, double scale,
                                   int pad = 0);

} // namespace dvexo::ocr
