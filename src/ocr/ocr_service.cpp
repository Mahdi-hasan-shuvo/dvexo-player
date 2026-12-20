// Windows.Media.Ocr backend. This is the only translation unit in the module that
// includes C++/WinRT headers.
#include "ocr/ocr_service.h"

#include "common/log.h"
#include "common/strings.h"
#include "ocr/ocr_image.h"
#include "ocr/ocr_languages.h"
#include "ocr/tesseract_backend.h"

#include <algorithm>
#include <cstring>
#include <objbase.h>
#include <thread>

#include <windows.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

namespace dvexo::ocr {
namespace {

namespace wmo = winrt::Windows::Media::Ocr;
namespace wgi = winrt::Windows::Graphics::Imaging;
namespace wss = winrt::Windows::Storage::Streams;
using winrt::Windows::Globalization::Language;

// Runs `fn` on a thread that is in the MTA. Inline when the caller already is;
// otherwise on a temporary thread so the caller's apartment is left untouched.
template <typename F> auto run_in_mta(F&& fn) -> decltype(fn()) {
    APTTYPE type{};
    APTTYPEQUALIFIER qual{};
    if (SUCCEEDED(CoGetApartmentType(&type, &qual)) && type == APTTYPE_MTA) return fn();
    std::optional<decltype(fn())> out;
    std::thread t([&] {
        // Plain CoInitializeEx (no throw). `fn` catches its own WinRT errors, so a failed
        // init simply surfaces as an error result from `fn`.
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        out.emplace(fn());
        if (SUCCEEDED(hr)) CoUninitialize();
    });
    t.join();
    return std::move(*out);
}

std::vector<std::wstring> installed_tags() {
    std::vector<std::wstring> tags;
    for (const auto& lang : wmo::OcrEngine::AvailableRecognizerLanguages())
        tags.emplace_back(lang.LanguageTag());
    return tags;
}

std::string hr_message(const winrt::hresult_error& e) {
    return std::format("Windows OCR error 0x{:08X}: {}", static_cast<uint32_t>(e.code().value),
                       narrow(e.message()));
}

Error fail(OcrFailure* f, OcrStatus status, std::string msg, std::vector<std::wstring> langs = {},
           std::wstring steps = {}) {
    if (f) {
        f->status = status;
        f->requested_languages = std::move(langs);
        f->install_steps = std::move(steps);
    }
    return Error{std::move(msg)};
}

Result<OcrResult> recognize_mta(const BgraImage& image, const OcrRequest& req, OcrFailure* failure) {
    try {
        const std::vector<std::wstring> installed = installed_tags();
        if (installed.empty()) {
            const std::wstring tag = req.languages.empty() ? L"en-US" : req.languages.front();
            return fail(failure, OcrStatus::NoLanguages, "No Windows OCR language is installed.",
                        req.languages, install_steps(tag));
        }

        OcrResult result;
        result.backend = L"windows";
        std::optional<std::wstring> chosen;
        for (const auto& want : req.languages) {
            auto m = match_language(want, installed);
            if (m && !chosen) chosen = m;
            if (!m) result.missing_languages.push_back(want);
        }

        wmo::OcrEngine engine{nullptr};
        if (chosen) {
            engine = wmo::OcrEngine::TryCreateFromLanguage(Language(*chosen));
        } else if (!req.languages.empty() && !req.fallback_to_profile) {
            std::string msg = "OCR language not installed: " + narrow(req.languages.front());
            if (TesseractBackend::status().installed) msg += " (Tesseract fallback not wired yet)";
            return fail(failure, OcrStatus::MissingLanguage, std::move(msg), result.missing_languages,
                        install_steps(req.languages.front()));
        } else {
            engine = wmo::OcrEngine::TryCreateFromUserProfileLanguages();
            if (!engine) engine = wmo::OcrEngine::TryCreateFromLanguage(Language(installed.front()));
        }
        if (!engine)
            return fail(failure, OcrStatus::BackendUnavailable, "Could not create the Windows OCR engine.");
        result.language = std::wstring(engine.RecognizerLanguage().LanguageTag());

        // Size the crop for the recognizer.
        RectI src{0, 0, image.width, image.height};
        if (req.region) src = *clamp_region(*req.region, image.width, image.height);
        ScalePolicy policy = req.scale;
        policy.max_dimension = static_cast<int>(wmo::OcrEngine::MaxImageDimension()) - 2 * policy.max_pad;
        const double scale = ocr_scale_factor(src.w, src.h, policy);
        const int pad = ocr_padding(static_cast<int>(src.w * scale), static_cast<int>(src.h * scale), policy);
        auto prepared = prepare_for_ocr(image, req.region, scale, pad);
        if (!prepared) return fail(failure, OcrStatus::InvalidInput, prepared.error());
        const BgraBuffer& buf = prepared.value();

        wss::Buffer wbuf(static_cast<uint32_t>(buf.pixels.size()));
        std::memcpy(wbuf.data(), buf.pixels.data(), buf.pixels.size());
        wbuf.Length(static_cast<uint32_t>(buf.pixels.size()));
        auto bitmap = wgi::SoftwareBitmap::CreateCopyFromBuffer(
            wbuf, wgi::BitmapPixelFormat::Bgra8, buf.width, buf.height, wgi::BitmapAlphaMode::Premultiplied);

        // Synchronous by design; we are on an MTA thread here.
        wmo::OcrResult r = engine.RecognizeAsync(bitmap).get();
        const double inv = 1.0 / scale;
        for (const auto& line : r.Lines()) {
            OcrLine out;
            out.text = std::wstring(line.Text());
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            for (const auto& word : line.Words()) {
                auto b = word.BoundingRect();
                x0 = std::min(x0, b.X);
                y0 = std::min(y0, b.Y);
                x1 = std::max(x1, b.X + b.Width);
                y1 = std::max(y1, b.Y + b.Height);
            }
            if (x1 >= x0) {
                out.box = {static_cast<float>((x0 - pad) * inv + src.x),
                           static_cast<float>((y0 - pad) * inv + src.y), static_cast<float>((x1 - x0) * inv),
                           static_cast<float>((y1 - y0) * inv)};
            }
            result.lines.push_back(std::move(out));
        }
        bitmap.Close();
        if (failure) *failure = {};
        return result;
    } catch (const winrt::hresult_error& e) {
        return fail(failure, OcrStatus::Failed, hr_message(e));
    } catch (const std::exception& e) {
        return fail(failure, OcrStatus::Failed, e.what());
    }
}

} // namespace

std::vector<std::wstring> OcrService::available_languages() const {
    return run_in_mta([]() -> std::vector<std::wstring> {
        try {
            return installed_tags();
        } catch (const winrt::hresult_error& e) {
            log::warn("ocr: languages unavailable: {}", hr_message(e));
            return {};
        }
    });
}

int OcrService::max_image_dimension() const {
    return run_in_mta([]() -> int {
        try {
            return static_cast<int>(wmo::OcrEngine::MaxImageDimension());
        } catch (const winrt::hresult_error&) {
            return 0;
        }
    });
}

Result<OcrResult> OcrService::recognize(const BgraImage& image, const OcrRequest& request,
                                        OcrFailure* failure) const {
    if (!image.valid()) return fail(failure, OcrStatus::InvalidInput, "invalid BGRA image");
    if (request.region && !clamp_region(*request.region, image.width, image.height))
        return fail(failure, OcrStatus::InvalidInput, "region is outside the image");
    return run_in_mta([&] { return recognize_mta(image, request, failure); });
}

} // namespace dvexo::ocr
