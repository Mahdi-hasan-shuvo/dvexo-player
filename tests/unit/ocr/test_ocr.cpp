#include "common/clock.h"
#include "common/strings.h"
#include "ocr/ocr_image.h"
#include "ocr/ocr_languages.h"
#include "ocr/ocr_service.h"
#include "ocr/tesseract_backend.h"
#include "text_render.h"

#include <cstdio>
#include <doctest/doctest.h>
#include <objbase.h>
#include <thread>

using namespace dvexo;
using namespace dvexo::ocr;

namespace {

struct ComMta {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComMta() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};

std::wstring upper(std::wstring s) {
    for (auto& c : s)
        c = static_cast<wchar_t>(towupper(c));
    return s;
}

bool has_english(const OcrService& svc) {
    auto langs = svc.available_languages();
    return match_language(L"en", langs).has_value();
}

void print_w(const char* label, const std::wstring& s) {
    std::printf("%s%s\n", label, narrow(s).c_str());
}

} // namespace

TEST_CASE("language matching") {
    std::vector<std::wstring> installed{L"en-US", L"de-DE"};
    CHECK(match_language(L"en-US", installed) == L"en-US");
    CHECK(match_language(L"EN-us", installed) == L"en-US");
    CHECK(match_language(L"en", installed) == L"en-US");
    CHECK(match_language(L"en-GB", installed) == L"en-US");
    CHECK_FALSE(match_language(L"bn", installed).has_value());
    CHECK_FALSE(match_language(L"", installed).has_value());
    CHECK(primary_subtag(L"zh-Hans-CN") == L"zh");
    CHECK(capability_name(L"bn-BD") == L"Language.OCR~~~bn-BD~0.0.1.0");
    auto steps = install_steps(L"bn");
    CHECK(steps.find(L"Language.OCR~~~bn-BD~0.0.1.0") != std::wstring::npos);
    CHECK(steps.find(L"Time & language") != std::wstring::npos);
    CHECK(steps.find(L"Tesseract") != std::wstring::npos);
}

TEST_CASE("one_line and text joining") {
    OcrResult r;
    r.lines = {{L"Hello  world", {}}, {L"  second\tline ", {}}, {L"", {}}, {L"end", {}}};
    CHECK(r.text() == L"Hello  world\n  second\tline \n\nend");
    CHECK(r.one_line() == L"Hello world second line end");
    OcrResult empty;
    CHECK(empty.one_line().empty());
    CHECK(empty.text().empty());
}

TEST_CASE("scale policy") {
    ScalePolicy p;
    CHECK(ocr_scale_factor(1920, 1080, p) == doctest::Approx(1.0));
    CHECK(ocr_scale_factor(200, 40, p) == doctest::Approx(3.0)); // 120 / 40
    CHECK(ocr_scale_factor(100, 20, p) == doctest::Approx(4.0)); // capped upscale
    CHECK(ocr_scale_factor(600, 180, p) == doctest::Approx(1.0));
    CHECK(ocr_scale_factor(20000, 1000, p) == doctest::Approx(0.5));         // fit to 10000
    CHECK(ocr_scale_factor(9000, 50, p) == doctest::Approx(10000.0 / 9000)); // upscale capped by max dim
    CHECK(ocr_padding(1000, 100, p) == 50);
    CHECK(ocr_padding(10, 10, p) == 8);
    CHECK(ocr_padding(4000, 4000, p) == 400);
}

TEST_CASE("crop and resample") {
    BgraBuffer img{4, 2, {}};
    img.pixels.resize(4 * 2 * 4);
    for (int i = 0; i < 8; ++i)
        img.pixels[static_cast<size_t>(i) * 4] = static_cast<uint8_t>(i * 10);
    auto crop = prepare_for_ocr(img.view(), RectI{1, 1, 2, 1}, 1.0);
    REQUIRE(crop.ok());
    CHECK(crop->width == 2);
    CHECK(crop->height == 1);
    CHECK(crop->pixels[0] == 50);
    CHECK(crop->pixels[4] == 60);
    auto up = prepare_for_ocr(img.view(), std::nullopt, 2.0);
    REQUIRE(up.ok());
    CHECK(up->width == 8);
    CHECK(up->height == 4);
    CHECK_FALSE(prepare_for_ocr(img.view(), RectI{10, 10, 2, 2}, 1.0).ok());
    // Edge-replicated padding.
    auto padded = prepare_for_ocr(img.view(), RectI{1, 1, 2, 1}, 1.0, 3);
    REQUIRE(padded.ok());
    CHECK(padded->width == 8);
    CHECK(padded->height == 7);
    CHECK(padded->pixels[0] == 50);               // top-left corner = crop (0,0)
    CHECK(padded->pixels[(3 * 8 + 3) * 4] == 50); // crop origin at (pad, pad)
    CHECK(padded->pixels[(6 * 8 + 7) * 4] == 60); // bottom-right corner = crop (1,0)
    CHECK(clamp_region({-5, -5, 7, 7}, 4, 2)->w == 2);
}

TEST_CASE("invalid input is rejected without touching WinRT") {
    OcrService svc;
    OcrFailure f;
    BgraImage bad{};
    auto r = svc.recognize(bad, OcrRequest{}, &f);
    CHECK_FALSE(r.ok());
    CHECK(f.status == OcrStatus::InvalidInput);
}

TEST_CASE("tesseract stub reports not installed") {
    auto s = TesseractBackend::status();
    CHECK_FALSE(s.installed);
    CHECK_FALSE(s.message.empty());
    CHECK(s.packs.size() == 2);
    CHECK(TesseractBackend::tesseract_code(L"bn-BD") == L"ben");
    CHECK(TesseractBackend::tesseract_code(L"en") == L"eng");
}

TEST_CASE("windows OCR recognizes rendered English text") {
    ComMta com;
    OcrService svc;
    auto langs = svc.available_languages();
    for (const auto& l : langs)
        print_w("installed OCR language: ", l);
    std::printf("MaxImageDimension: %d\n", svc.max_image_dimension());
    if (!has_english(svc)) {
        MESSAGE("No English OCR language installed; skipping recognition checks.");
        return;
    }
    test::TextRenderOptions o;
    auto img = test::render_text(L"Hello DVEXO 12345", o);
    REQUIRE(test::count_dark_pixels(img) > 500);

    OcrFailure f;
    auto r = svc.recognize(img.view(), std::nullopt, {L"en"}, &f);
    REQUIRE_MESSAGE(r.ok(), r.error());
    print_w("recognized: ", r->text());
    const std::wstring t = upper(r->one_line());
    CHECK(t.find(L"HELLO") != std::wstring::npos);
    CHECK(t.find(L"DVEXO") != std::wstring::npos);
    CHECK(t.find(L"12345") != std::wstring::npos);
    CHECK(r->language.starts_with(L"en"));
    CHECK(r->backend == L"windows");
    REQUIRE_FALSE(r->lines.empty());
    CHECK(r->lines[0].box.w > 100); // box in source pixels

    // Latency on a 1080p frame with one subtitle-like line (whole frame, no region).
    test::TextRenderOptions hd;
    hd.width = 1920;
    hd.height = 1080;
    hd.font_px = 48;
    hd.x = 500;
    hd.y = 900;
    auto frame = test::render_text(L"The quick brown fox jumps", hd);
    svc.recognize(frame.view(), std::nullopt, {L"en"}); // warm-up (loads the recognizer)
    const int64_t t0 = now_ms();
    auto rf = svc.recognize(frame.view(), std::nullopt, {L"en"});
    const int64_t t1 = now_ms();
    REQUIRE(rf.ok());
    std::printf("1080p full-frame OCR: %lld ms, text: %s\n", static_cast<long long>(t1 - t0),
                narrow(rf->one_line()).c_str());
    CHECK(upper(rf->one_line()).find(L"QUICK") != std::wstring::npos);
}

TEST_CASE("region crop limits recognition to the region, small crops upscale") {
    ComMta com;
    OcrService svc;
    if (!has_english(svc)) return;
    test::TextRenderOptions o;
    o.width = 1200;
    o.height = 300;
    o.font_px = 40;
    // Two lines: "Alpha" near the top, "Omega" lower down.
    auto img = test::render_text(L"Alpha\n\n\nOmega", o);
    // Region around the second line only (line height ~ 53 px at 40 px Segoe UI).
    RectI region{0, 170, 600, 100};
    auto r = svc.recognize(img.view(), region, {L"en-US"});
    REQUIRE_MESSAGE(r.ok(), r.error());
    print_w("region text: ", r->text());
    const std::wstring t = upper(r->one_line());
    CHECK(t.find(L"OMEGA") != std::wstring::npos);
    CHECK(t.find(L"ALPHA") == std::wstring::npos);
    REQUIRE_FALSE(r->lines.empty());
    CHECK(r->lines[0].box.y >= 170.0f); // mapped back into source coordinates

    // Tiny text (12 px) in a tinyopt crop: upscaling must make it readable.
    test::TextRenderOptions tinyopt;
    tinyopt.width = 240;
    tinyopt.height = 40;
    tinyopt.font_px = 13;
    tinyopt.x = 4;
    tinyopt.y = 8;
    auto tiny = test::render_text(L"Subtitle 2024", tinyopt);
    auto rt = svc.recognize(tiny.view(), std::nullopt, {L"en"});
    REQUIRE_MESSAGE(rt.ok(), rt.error());
    print_w("tiny text: ", rt->text());
    CHECK(upper(rt->one_line()).find(L"SUBTITLE") != std::wstring::npos);
}

TEST_CASE("missing language yields structured status") {
    ComMta com;
    OcrService svc;
    if (svc.available_languages().empty()) {
        MESSAGE("No OCR languages at all; checking NoLanguages instead.");
    }
    test::TextRenderOptions o;
    auto img = test::render_text(L"Hello", o);
    OcrFailure f;
    auto r = svc.recognize(img.view(), std::nullopt, {L"xx-XX"}, &f);
    CHECK_FALSE(r.ok());
    CHECK((f.status == OcrStatus::MissingLanguage || f.status == OcrStatus::NoLanguages));
    REQUIRE(f.requested_languages.size() == 1);
    CHECK(f.requested_languages[0] == L"xx-XX");
    CHECK(f.install_steps.find(L"Language.OCR~~~xx-XX~0.0.1.0") != std::wstring::npos);

    // Fallback mode: uses the profile language and lists what was missing.
    if (has_english(svc)) {
        OcrRequest req;
        req.languages = {L"xx-XX"};
        req.fallback_to_profile = true;
        auto r2 = svc.recognize(img.view(), req);
        REQUIRE_MESSAGE(r2.ok(), r2.error());
        REQUIRE(r2->missing_languages.size() == 1);
        CHECK(r2->missing_languages[0] == L"xx-XX");
    }
}

TEST_CASE("Bangla: render with bundled Noto Sans Bengali, OCR if a bn recognizer exists") {
    ComMta com;
    test::TextRenderOptions o;
    o.family = L"Noto Sans Bengali";
    o.font_file =
        std::filesystem::path(DVEXO_SOURCE_DIR) / L"src/ui/assets/fonts/NotoSansBengali-Regular.ttf";
    REQUIRE(std::filesystem::exists(o.font_file));
    const std::wstring bangla = L"\u09AC\u09BE\u0982\u09B2\u09BE \u09B2\u09C7\u0996\u09BE"; // বাংলা লেখা
    auto img = test::render_text(bangla, o);
    CHECK(test::count_dark_pixels(img) > 500);

    OcrService svc;
    OcrFailure f;
    auto r = svc.recognize(img.view(), std::nullopt, {L"bn-BD", L"bn"}, &f);
    if (r.ok()) {
        print_w("Bangla OCR: ", r->text());
        CHECK(r->language.starts_with(L"bn"));
        CHECK(r->one_line().find(L"\u09AC\u09BE\u0982\u09B2\u09BE") != std::wstring::npos);
    } else {
        CHECK((f.status == OcrStatus::MissingLanguage || f.status == OcrStatus::NoLanguages));
        std::printf("Bangla OCR unavailable: %s\n", r.error().c_str());
        print_w("", f.install_steps);
    }
}

TEST_CASE("recognize from an STA thread does not change its apartment") {
    OcrService svc;
    bool ran = false;
    std::thread t([&] {
        CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        test::TextRenderOptions o;
        auto img = test::render_text(L"Hello DVEXO", o);
        auto langs = svc.available_languages();
        if (match_language(L"en", langs)) {
            auto r = svc.recognize(img.view(), std::nullopt, {L"en"});
            CHECK(r.ok());
            if (r.ok()) CHECK(upper(r->one_line()).find(L"DVEXO") != std::wstring::npos);
        }
        APTTYPE type{};
        APTTYPEQUALIFIER q{};
        CHECK(SUCCEEDED(CoGetApartmentType(&type, &q)));
        CHECK((type == APTTYPE_MAINSTA || type == APTTYPE_STA));
        CoUninitialize();
        ran = true;
    });
    t.join();
    CHECK(ran);
}

TEST_CASE("robustness sweep: crops around one line of 40 px text") {
    ComMta com;
    OcrService svc;
    if (!has_english(svc)) return;
    test::TextRenderOptions o;
    o.width = 1200;
    o.height = 300;
    o.font_px = 40;
    auto img = test::render_text(L"Alpha\n\n\nOmega", o); // "Omega" rows ~195..231
    int ok = 0, n = 0;
    for (int y0 : {160, 170, 180, 190})
        for (int h : {45, 60, 80, 100, 120})
            for (int w : {200, 300, 400, 600, 900, 1200}) {
                if (y0 + h < 232) continue;
                auto r = svc.recognize(img.view(), RectI{0, y0, w, h}, {L"en"});
                const bool good = r.ok() && upper(r->one_line()).find(L"OMEGA") != std::wstring::npos;
                ++n;
                ok += good ? 1 : 0;
                if (!good) std::printf("  miss: y=%d h=%d w=%d\n", y0, h, w);
            }
    std::printf("crop sweep: %d/%d recognized\n", ok, n);
    CHECK(ok * 100 >= n * 95);
}

TEST_CASE("robustness sweep: tiny text 9-20 px") {
    ComMta com;
    OcrService svc;
    if (!has_english(svc)) return;
    int ok = 0, n = 0;
    for (int fs : {9, 11, 13, 16, 20})
        for (int w : {160, 260, 400}) {
            test::TextRenderOptions t;
            t.font_px = static_cast<float>(fs);
            t.width = w;
            t.height = static_cast<int>(fs * 2.2);
            t.x = 3;
            t.y = fs * 0.4f;
            auto im = test::render_text(L"Subtitle 2024", t);
            auto r = svc.recognize(im.view(), std::nullopt, {L"en"});
            ++n;
            ok += (r.ok() && upper(r->one_line()).find(L"SUBTITLE") != std::wstring::npos) ? 1 : 0;
        }
    std::printf("tiny-text sweep: %d/%d recognized\n", ok, n);
    CHECK(ok * 100 >= n * 90);
}
