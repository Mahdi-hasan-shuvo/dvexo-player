#include "common/clock.h"
#include "common/strings.h"
#include "image_writer.h"
#include "imageview/image_metadata.h"
#include "imageview/orientation.h"

#include <chrono>
#include "imageview/wic_decoder.h"

#include <algorithm>
#include <cstdio>
#include <doctest/doctest.h>
#include <fstream>

using namespace dvexo;
using namespace dvexo::imageview;
using dvexo::test::Format;

namespace {

test::PixelFn quads(int w, int h) {
    return [w, h](int x, int y) { return test::quadrant_color(x, y, w, h); };
}

test::PixelFn solid(uint8_t b, uint8_t g, uint8_t r) {
    return [=](int, int) { return test::Bgra{b, g, r, 255}; };
}

bool near_px(const DecodedImage& img, int x, int y, test::Bgra c, int tol = 40) {
    const uint8_t* p = img.bgra.data() + (static_cast<size_t>(y) * img.width + x) * 4;
    return std::abs(p[0] - c.b) <= tol && std::abs(p[1] - c.g) <= tol && std::abs(p[2] - c.r) <= tol;
}

} // namespace

TEST_CASE("decode PNG/JPEG/TIFF/BMP sizes and pixels") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_formats");
    const int w = 64, h = 32;
    struct F {
        Format fmt;
        const wchar_t* name;
    } fs[] = {
        {Format::Png, L"a.png"}, {Format::Jpeg, L"a.jpg"}, {Format::Tiff, L"a.tif"}, {Format::Bmp, L"a.bmp"}};
    for (auto& f : fs) {
        CAPTURE(narrow(f.name));
        test::write_image(dir / f.name, f.fmt, w, h, {quads(w, h)});
        auto img = decode(dir / f.name);
        REQUIRE_MESSAGE(img.ok(), (img.ok() ? std::string() : img.error()));
        CHECK(img->width == w);
        CHECK(img->height == h);
        CHECK(img->bgra.size() == static_cast<size_t>(w) * h * 4);
        CHECK(near_px(*img, 8, 8, test::quadrant_color(8, 8, w, h)));
        CHECK(near_px(*img, 56, 24, test::quadrant_color(56, 24, w, h)));
        CHECK_FALSE(img->info.container.empty());
    }
}

TEST_CASE("max_edge downscales, never upscales") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_scale");
    test::write_image(dir / L"big.png", Format::Png, 400, 200, {quads(400, 200)});
    auto img = decode(dir / L"big.png", 100);
    REQUIRE(img.ok());
    CHECK(img->width == 100);
    CHECK(img->height == 50);
    CHECK(img->info.width == 400); // info reports the full size
    auto same = decode(dir / L"big.png", 1000);
    REQUIRE(same.ok());
    CHECK(same->width == 400);
    auto src = open_source(dir / L"big.png", DecodeOptions{64});
    REQUIRE(src.ok());
    CHECK(src->width == 64);
    CHECK(src->height == 32);
    CHECK(src->source != nullptr);
    int ow = 0, oh = 0;
    fit_within(3000, 1000, 300, ow, oh);
    CHECK((ow == 300 && oh == 100));
}

TEST_CASE("EXIF orientation is applied (all 8 values, JPEG)") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_orient");
    const int w = 64, h = 32;
    for (int o = 1; o <= 8; ++o) {
        CAPTURE(o);
        auto p = dir / (L"o" + std::to_wstring(o) + L".jpg");
        test::WriteOptions wo;
        wo.orientation = o;
        test::write_image(p, Format::Jpeg, w, h, {quads(w, h)}, wo);
        auto img = decode(p);
        REQUIRE(img.ok());
        CHECK(img->info.orientation == o);
        const bool swap = orientation_transform(o).swaps_axes();
        CHECK(img->width == (swap ? h : w));
        CHECK(img->height == (swap ? w : h));
        // Each source quadrant centre must land where apply_orientation says.
        for (auto [sx, sy] : {std::pair{16, 8}, std::pair{48, 8}, std::pair{16, 24}, std::pair{48, 24}}) {
            int dx = 0, dy = 0;
            apply_orientation(o, w, h, sx, sy, dx, dy);
            CHECK(near_px(*img, dx, dy, test::quadrant_color(sx, sy, w, h)));
        }
        DecodeOptions raw;
        raw.apply_orientation = false;
        auto r = decode(p, raw);
        REQUIRE(r.ok());
        CHECK(r->width == w);
    }
}

TEST_CASE("rotated photos decode about as fast as upright ones") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_orient_speed");
    const int w = 1600, h = 1000;
    double ms[2]{};
    for (int i = 0; i < 2; ++i) {
        auto p = dir / (i ? L"rotated.jpg" : L"upright.jpg");
        test::WriteOptions wo;
        wo.orientation = i ? 6 : 1;
        test::write_image(p, Format::Jpeg, w, h, {quads(w, h)}, wo);
        const auto t0 = std::chrono::steady_clock::now();
        REQUIRE(decode(p).ok());
        ms[i] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
    MESSAGE("upright " << ms[0] << " ms, rotated " << ms[1] << " ms");
    CHECK(ms[1] < 500 + ms[0] * 5);  // was 3000 ms when the rotator read from the decoder
}

TEST_CASE("metadata: camera, exposure, no GPS") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_meta");
    test::WriteOptions wo;
    wo.orientation = 6;
    wo.make = "DVEXO Optics";
    wo.model = "Test Cam 1";
    wo.exif_exposure = true;
    test::write_image(dir / L"m.jpg", Format::Jpeg, 40, 20, {quads(40, 20)}, wo);
    auto m = read_metadata(dir / L"m.jpg");
    REQUIRE_MESSAGE(m.ok(), (m.ok() ? std::string() : m.error()));
    CHECK(m->camera_make == L"DVEXO Optics");
    CHECK(m->camera_model == L"Test Cam 1");
    CHECK(m->info.width == 20);
    CHECK(m->info.height == 40);
    CHECK(m->file_size > 0);
    REQUIRE(m->exposure_s.has_value());
    CHECK(*m->exposure_s == doctest::Approx(1.0 / 125));
    CHECK(m->exposure_text() == L"1/125 s");
    REQUIRE(m->f_number.has_value());
    CHECK(*m->f_number == doctest::Approx(2.8));
    REQUIRE(m->iso.has_value());
    CHECK(*m->iso == 400);
    REQUIRE(m->focal_length_mm.has_value());
    CHECK(*m->focal_length_mm == doctest::Approx(35));
    CHECK(m->date_taken == L"2024-05-01 10:20:30");
    CHECK_FALSE(m->has_gps);

    test::write_image(dir / L"plain.png", Format::Png, 8, 8, {quads(8, 8)});
    auto p = read_metadata(dir / L"plain.png");
    REQUIRE(p.ok());
    CHECK(p->camera_make.empty());
    CHECK_FALSE(p->exposure_s.has_value());
}

TEST_CASE("ICC description parsing") {
    // Minimal v2 profile with a 'desc' textDescriptionType tag.
    std::vector<uint8_t> icc(132 + 12, 0);
    auto put32 = [&](size_t at, uint32_t v) {
        if (icc.size() < at + 4) icc.resize(at + 4);
        icc[at] = static_cast<uint8_t>(v >> 24);
        icc[at + 1] = static_cast<uint8_t>(v >> 16);
        icc[at + 2] = static_cast<uint8_t>(v >> 8);
        icc[at + 3] = static_cast<uint8_t>(v);
    };
    const std::string name = "Display P3";
    put32(128, 1);
    put32(132, 0x64657363);
    put32(136, 144);
    put32(140, static_cast<uint32_t>(12 + name.size() + 1));
    put32(144, 0x64657363);
    put32(152, static_cast<uint32_t>(name.size() + 1));
    icc.resize(156 + name.size() + 1, 0);
    std::copy(name.begin(), name.end(), icc.begin() + 156);
    CHECK(parse_icc_description(icc) == L"Display P3");
    // Truncated / garbage input never reads out of bounds.
    CHECK(parse_icc_description(std::span(icc).first(140)).empty());
    std::vector<uint8_t> junk(200, 0xFF);
    CHECK(parse_icc_description(junk).empty());
    CHECK(normalize_exif_date(L"2024:05:01 10:20:30") == L"2024-05-01 10:20:30");
}

TEST_CASE("GIF animation: frames, delays, compositing") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_gif");
    auto p = dir / L"anim.gif";
    test::write_image(p, Format::Gif, 20, 10, {solid(0, 0, 255), solid(255, 0, 0)}, {}, 30);
    auto info = probe(p);
    REQUIRE(info.ok());
    CHECK(info->frame_count == 2);
    CHECK(info->animated);

    AnimationDecoder anim;
    REQUIRE(anim.open(p).ok());
    CHECK(anim.frame_count() == 2);
    auto f0 = anim.next();
    REQUIRE(f0.ok());
    CHECK(f0->width == 20);
    CHECK(f0->height == 10);
    CHECK(f0->delay_ms == 300);
    CHECK(f0->bgra[2] > 200); // red
    auto f1 = anim.next();
    REQUIRE(f1.ok());
    CHECK(f1->index == 1);
    CHECK(f1->bgra[0] > 200); // blue
    auto f2 = anim.next();    // loops
    REQUIRE(f2.ok());
    CHECK(f2->index == 0);

    AnimationDecoder small;
    REQUIRE(small.open(p, 10).ok());
    auto s0 = small.next();
    REQUIRE(s0.ok());
    CHECK(s0->width == 10);
    CHECK(s0->height == 5);

    // Still decode gives the first frame.
    auto still = decode(p);
    REQUIRE(still.ok());
    CHECK(still->info.frame_count == 2);
}

TEST_CASE("bad files fail cleanly") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_bad");
    {
        std::ofstream(dir / L"zero.jpg", std::ios::binary);
    }
    {
        std::ofstream f(dir / L"garbage.png", std::ios::binary);
        f << "\x89PNG\r\n\x1a\n this is not really a png";
    }
    {
        // Valid JPEG header, then truncated.
        test::write_image(dir / L"full.jpg", Format::Jpeg, 64, 64, {quads(64, 64)});
        std::ifstream in(dir / L"full.jpg", std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(in)), {});
        std::ofstream out(dir / L"trunc.jpg", std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size() / 3));
    }
    CHECK_FALSE(decode(dir / L"zero.jpg").ok());
    CHECK_FALSE(decode(dir / L"garbage.png").ok());
    CHECK_FALSE(decode(dir / L"missing.png").ok());
    auto t = decode(dir / L"trunc.jpg"); // WIC may return partial data or an error; must not crash
    MESSAGE("truncated JPEG: " << (t.ok() ? std::string("decoded (partial)") : t.error()));
    CHECK_FALSE(read_metadata(dir / L"zero.jpg").ok());
    AnimationDecoder a;
    CHECK_FALSE(a.open(dir / L"zero.jpg").ok());
}

TEST_CASE("Bangla file name decodes") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_bangla");
    auto p = dir / L"\u099B\u09AC\u09BF \u09E7.png"; // ছবি ১.png
    test::write_image(p, Format::Png, 10, 10, {quads(10, 10)});
    auto img = decode(p);
    REQUIRE(img.ok());
    CHECK(img->width == 10);
}

TEST_CASE("supported extensions come from installed decoders") {
    test::ComInit com;
    const auto& e = supported_extensions();
    std::string all;
    for (const auto& x : e)
        all += narrow(x) + " ";
    std::printf("WIC extensions: %s\n", all.c_str());
    for (const wchar_t* need : {L"jpg", L"jpeg", L"png", L"gif", L"bmp", L"tif", L"tiff", L"ico"})
        CHECK_MESSAGE(std::find(e.begin(), e.end(), need) != e.end(), narrow(need));
    CHECK(is_supported_image(L"C:\\x\\photo.JPG"));
    CHECK_FALSE(is_supported_image(L"C:\\x\\movie.mkv"));
    CHECK_FALSE(is_supported_image(L"C:\\x\\noext"));
}

TEST_CASE("downscaled open of a 24 MP JPEG is faster than full decode") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"wic_perf");
    const int w = 6000, h = 4000;
    test::write_image(dir / L"big.jpg", Format::Jpeg, w, h, {[](int x, int y) {
                          return test::Bgra{static_cast<uint8_t>(x), static_cast<uint8_t>(y),
                                            static_cast<uint8_t>(x ^ y), 255};
                      }});
    auto time_decode = [&](int max_edge) {
        const int64_t t0 = now_ms();
        auto img = decode(dir / L"big.jpg", max_edge);
        const int64_t t1 = now_ms();
        REQUIRE(img.ok());
        return t1 - t0;
    };
    time_decode(0); // warm file cache
    const auto full = time_decode(0);
    const auto fit1080 = time_decode(1920);
    const auto thumb = time_decode(256);
    std::printf("24 MP JPEG decode: full %lld ms, max_edge 1920 %lld ms, max_edge 256 %lld ms\n",
                static_cast<long long>(full), static_cast<long long>(fit1080), static_cast<long long>(thumb));
    CHECK(thumb < full);
}
