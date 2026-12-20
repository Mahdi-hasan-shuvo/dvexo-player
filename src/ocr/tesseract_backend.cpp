#include "ocr/tesseract_backend.h"

#include "common/paths.h"
#include "ocr/ocr_languages.h"

#include <filesystem>
#include <system_error>

namespace dvexo::ocr {

TesseractStatus TesseractBackend::status() {
    TesseractStatus s;
    // Placeholder sizes (tessdata_fast-class models plus a minimal engine build).
    // They must be replaced by the real artifact sizes once a download source is chosen (QUESTIONS Q4).
    s.runtime_download_bytes = 12ull * 1024 * 1024;
    s.packs = {{L"eng", L"English", 4ull * 1024 * 1024}, {L"ben", L"Bangla", 2ull * 1024 * 1024}};

    std::error_code ec;
    const auto dir = paths::cache_dir() / L"ocr" / L"tesseract";
    const bool engine = std::filesystem::exists(dir / L"tesseract.dll", ec);
    for (const auto& p : s.packs)
        if (std::filesystem::exists(dir / L"tessdata" / (p.language + L".traineddata"), ec))
            s.installed_languages.push_back(p.language);
    // Even with files present, the engine binding is not implemented yet.
    s.installed = false;
    s.message = engine ? L"Tesseract files found, but this build cannot load them yet."
                       : L"Tesseract is not installed. It is an optional download (English and Bangla).";
    return s;
}

std::wstring TesseractBackend::tesseract_code(std::wstring_view bcp47) {
    const std::wstring p = primary_subtag(bcp47);
    if (p == L"bn") return L"ben";
    if (p == L"en") return L"eng";
    return {};
}

} // namespace dvexo::ocr
