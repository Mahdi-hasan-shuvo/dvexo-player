#include "clip/clip_plan.h"

#include <doctest/doctest.h>
#include <set>
#include <vector>

using namespace dvexo::clip;

TEST_CASE("lossless cut snaps in to previous keyframe") {
    std::vector<double> kf{10.0, 0.0, 5.0, 15.0}; // unsorted on purpose
    CutRequest r{12.3, 20.0, 60.0, kf, CutMode::Lossless};
    auto p = plan_cut(r);
    REQUIRE(p.ok());
    CHECK(p->start_s == doctest::Approx(10.0));
    CHECK(p->end_s == doctest::Approx(20.0));
    CHECK(p->snap_delta_s == doctest::Approx(2.3));
    CHECK(p->snapped);
    CHECK(p->length_s() == doctest::Approx(10.0));
}

TEST_CASE("in mark on (or within 1 ms of) a keyframe does not snap") {
    std::vector<double> kf{0.0, 5.0, 10.0};
    auto p = plan_cut({5.0, 8.0, 60.0, kf});
    REQUIRE(p.ok());
    CHECK_FALSE(p->snapped);
    CHECK(p->start_s == doctest::Approx(5.0));
    auto q = plan_cut({4.9995, 8.0, 60.0, kf});
    REQUIRE(q.ok());
    CHECK_FALSE(q->snapped);
    CHECK(q->start_s == doctest::Approx(4.9995));
}

TEST_CASE("no earlier keyframe starts at zero; unknown keyframes flagged") {
    std::vector<double> kf{3.0};
    auto p = plan_cut({1.0, 2.0, 10.0, kf});
    REQUIRE(p.ok());
    CHECK(p->start_s == 0.0);
    CHECK(p->snap_delta_s == doctest::Approx(1.0));
    auto u = plan_cut({1.0, 2.0, 10.0, {}});
    REQUIRE(u.ok());
    CHECK_FALSE(u->keyframes_known);
    CHECK_FALSE(u->snapped);
}

TEST_CASE("reencode mode is precise") {
    std::vector<double> kf{0.0, 10.0};
    auto p = plan_cut({7.5, 9.0, 60.0, kf, CutMode::Reencode});
    REQUIRE(p.ok());
    CHECK(p->start_s == doctest::Approx(7.5));
    CHECK_FALSE(p->snapped);
}

TEST_CASE("range validation") {
    CHECK_FALSE(plan_cut({5.0, 5.0, 60.0, {}}).ok());
    CHECK_FALSE(plan_cut({6.0, 5.0, 60.0, {}}).ok());
    CHECK_FALSE(plan_cut({-1.0, 5.0, 60.0, {}}).ok());
    CHECK_FALSE(plan_cut({5.0, 5.05, 60.0, {}}).ok());
    CHECK_FALSE(plan_cut({61.0, 62.0, 60.0, {}}).ok());
    CHECK_FALSE(plan_cut({50.0, 70.0, 60.0, {}}).ok());
    auto clamp = plan_cut({50.0, 60.2, 60.0, {}});
    REQUIRE(clamp.ok());
    CHECK(clamp->end_s == doctest::Approx(60.0));
    CHECK(plan_cut({50.0, 500.0, 0.0, {}}).ok()); // unknown duration: out not bounded
}

TEST_CASE("timestamps") {
    CHECK(file_timestamp(83.9) == L"00-01-23");
    CHECK(file_timestamp(3723) == L"01-02-03");
    CHECK(file_timestamp(-4) == L"00-00-00");
    CHECK(display_timestamp(83.44) == L"01:23.4");
    CHECK(display_timestamp(3723.0) == L"1:02:03.0");
}

TEST_CASE("clip file names") {
    CHECK(clip_file_name(L"C:\\v\\Holiday.mkv", 83, 130) == L"Holiday [00-01-23 \u2013 00-02-10].mkv");
    CHECK(clip_file_name(L"C:\\v\\Holiday.mkv", 83, 130, L"webp") ==
          L"Holiday [00-01-23 \u2013 00-02-10].webp");
    // Bangla stem survives.
    CHECK(clip_file_name(L"D:\\\u09AC\u09BE\u0982\u09B2\u09BE.mp4", 0, 5) ==
          L"\u09AC\u09BE\u0982\u09B2\u09BE [00-00-00 \u2013 00-00-05].mp4");
    // Very long stem is shortened to fit 255 units.
    std::wstring longstem(400, L'x');
    auto n = clip_file_name(L"C:\\" + longstem + L".mp4", 0, 1);
    CHECK(n.size() <= 250);
    CHECK(n.ends_with(L"].mp4"));
}

TEST_CASE("unique output path suffixes instead of overwriting") {
    std::set<std::wstring> existing{L"C:\\out\\a [x].mp4", L"C:\\out\\a [x] (2).mp4"};
    auto exists = [&](const std::filesystem::path& p) { return existing.count(p.wstring()) > 0; };
    CHECK(unique_output_path(L"C:\\out", L"b.mp4", exists).wstring() == L"C:\\out\\b.mp4");
    CHECK(unique_output_path(L"C:\\out", L"a [x].mp4", exists).wstring() == L"C:\\out\\a [x] (3).mp4");
}

TEST_CASE("animation export bounding") {
    AnimRequest r;
    r.format = AnimFormat::Gif;
    r.source_width = 1920;
    r.source_height = 1080;
    r.source_fps = 29.97;
    r.start_s = 10;
    r.end_s = 40; // 30 s requested
    auto p = bound_anim_export(r);
    REQUIRE(p.ok());
    CHECK(p->duration_limited);
    CHECK(p->duration_s <= 15.0);
    CHECK(p->width <= 640);
    CHECK(p->width % 2 == 0);
    CHECK(p->height % 2 == 0);
    CHECK(p->fps <= 15.0);
    CHECK(p->estimated_bytes <= AnimLimits{}.max_bytes);

    // Small source, short clip: nothing limited.
    AnimRequest s;
    s.format = AnimFormat::WebP;
    s.source_width = 320;
    s.source_height = 240;
    s.source_fps = 10;
    s.start_s = 0;
    s.end_s = 2;
    auto q = bound_anim_export(s);
    REQUIRE(q.ok());
    CHECK(q->width == 320);
    CHECK(q->height == 240);
    CHECK(q->fps == doctest::Approx(10));
    CHECK_FALSE(q->size_limited);
    CHECK_FALSE(q->width_limited);

    // Tight byte budget forces size reduction.
    AnimLimits tight;
    tight.max_bytes = 2ull * 1024 * 1024;
    auto t = bound_anim_export(r, tight);
    REQUIRE(t.ok());
    CHECK(t->size_limited);
    CHECK(t->estimated_bytes <= tight.max_bytes);

    AnimRequest bad = r;
    bad.end_s = bad.start_s;
    CHECK_FALSE(bound_anim_export(bad).ok());
}
