#pragma once
// Optional Tesseract (Apache-2.0) backend. This session ships only the interface:
// nothing is downloaded or bundled, so status() always reports "not installed".
// The UI uses download_size_bytes to show the size before asking to download (spec M4).
#include <cstdint>
#include <string>
#include <vector>

namespace dvexo::ocr {

struct TesseractPack {
    std::wstring language;       // Tesseract code: "eng", "ben"
    std::wstring display_name;   // "English", "Bangla"
    uint64_t download_bytes = 0; // PLACEHOLDER estimate, confirm against the real release
};

struct TesseractStatus {
    bool installed = false;
    std::wstring message;
    uint64_t runtime_download_bytes = 0;           // PLACEHOLDER estimate for the engine DLLs
    std::vector<TesseractPack> packs;              // packs offered for download
    std::vector<std::wstring> installed_languages; // Tesseract codes found on disk
};

class TesseractBackend {
public:
    // Inspects <cache_dir>\ocr\tesseract for an installed engine. Never touches the network.
    static TesseractStatus status();

    // Maps a BCP-47 tag to a Tesseract code ("bn-BD" -> "ben", "en" -> "eng"). Empty if unknown.
    static std::wstring tesseract_code(std::wstring_view bcp47);
};

} // namespace dvexo::ocr
