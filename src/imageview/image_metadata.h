#pragma once
// EXIF / basic metadata for the image info panel. Requires COM on the calling thread.
// GPS coordinates are deliberately not read: only their presence (privacy default).
#include "common/result.h"
#include "imageview/wic_decoder.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

namespace dvexo::imageview {

struct ImageMetadata {
    ImageInfo info;
    uint64_t file_size = 0;
    std::wstring camera_make;
    std::wstring camera_model;
    std::wstring date_taken; // "YYYY-MM-DD HH:MM:SS" as stored (camera local time)
    std::optional<double> exposure_s;
    std::optional<double> f_number;
    std::optional<uint32_t> iso;
    std::optional<double> focal_length_mm;
    bool has_gps = false;
    std::wstring color_profile; // ICC description, or "sRGB" from EXIF ColorSpace

    // "1/125 s", "2.5 s". Empty when unknown.
    [[nodiscard]] std::wstring exposure_text() const;
};

Result<ImageMetadata> read_metadata(const std::filesystem::path& path);

// Description from an ICC profile ('desc' v2 textDescription or v4 'mluc'). Pure, bounds-checked.
std::wstring parse_icc_description(std::span<const uint8_t> icc);

// "2024:05:01 10:20:30" -> "2024-05-01 10:20:30". Pure. Returns input when not EXIF-shaped.
std::wstring normalize_exif_date(std::wstring_view s);

} // namespace dvexo::imageview
