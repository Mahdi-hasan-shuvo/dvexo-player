#pragma once
// OcrService: recognize text in a BGRA frame. Backend order: Windows.Media.Ocr,
// then Tesseract (interface only for now, reports "not installed").
//
// Threading: every call is synchronous and may take 50-500 ms, so call it from a
// worker thread, never the UI thread. It is safe to call from any thread:
//   * on an MTA thread the work runs inline;
//   * on an STA thread, or a thread with no COM apartment, the work runs on a
//     short-lived internal MTA thread, so the caller's apartment is never changed
//     (blocking .get() on a WinRT async is not allowed on an STA).
// Lifetime: the WinRT OcrEngine is created per call and released before the call
// returns, so nothing stays loaded after OCR (spec M4: "unloads after use").
// No WinRT types appear in this header.
#include "common/result.h"
#include "ocr/ocr_image.h"
#include "ocr/ocr_types.h"

#include <optional>
#include <string>
#include <vector>

namespace dvexo::ocr {

struct OcrRequest {
    std::optional<RectI> region; // crop in image pixels; whole image when empty
    // Preferred BCP-47 tags in order, e.g. {L"bn", L"en"}. The first installed one wins.
    // Empty = the user's Windows profile languages.
    std::vector<std::wstring> languages;
    // When none of `languages` is installed: false -> fail with MissingLanguage;
    // true -> use the profile languages and list the missing ones in the result.
    bool fallback_to_profile = false;
    // Crop scaling/padding. max_dimension is overridden by OcrEngine::MaxImageDimension.
    ScalePolicy scale;
};

class OcrService {
public:
    // Installed Windows OCR recognizer languages (BCP-47 tags). Empty if none / unavailable.
    std::vector<std::wstring> available_languages() const;

    // Largest image side Windows OCR accepts (OcrEngine::MaxImageDimension), 0 if unavailable.
    int max_image_dimension() const;

    // Recognize text. On failure the error message is human readable; `failure`, when
    // given, receives the structured status (MissingLanguage + install steps, ...).
    Result<OcrResult> recognize(const BgraImage& image, const OcrRequest& request,
                                OcrFailure* failure = nullptr) const;

    // Convenience overload matching the module brief.
    Result<OcrResult> recognize(const BgraImage& image, std::optional<RectI> region,
                                const std::vector<std::wstring>& languages,
                                OcrFailure* failure = nullptr) const {
        OcrRequest r;
        r.region = region;
        r.languages = languages;
        return recognize(image, r, failure);
    }
};

} // namespace dvexo::ocr
