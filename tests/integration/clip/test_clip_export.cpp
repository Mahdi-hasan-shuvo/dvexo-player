#include "core/clip_export.h"
#include "core/frame_grabber.h"
#include "common/paths.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace dvexo;

namespace {
fs::path out_dir() {
    auto d = paths::exe_dir() / L"test_tmp" / L"clip";
    fs::create_directories(d);
    return d;
}
double probe_duration(const fs::path& p) {
    core::FrameGrabber g;
    auto r = g.open(p);
    if (!r.ok()) FAIL(r.error());
    return r->duration_s;
}
} // namespace

TEST_CASE("lossless export writes only the requested range") {
    for (const wchar_t* name : {L"h264_1080p.mp4", L"hevc_720p.mkv"}) {
        const fs::path src = fs::path(DVEXO_SAMPLES_DIR) / name;
        if (!fs::exists(src)) {
            MESSAGE("sample missing, run tools/make_samples.py");
            continue;
        }
        const fs::path out = out_dir() / (fs::path(name).stem().wstring() + L"_clip" + fs::path(name).extension().wstring());
        fs::remove(out);
        auto st = core::export_clip_lossless({src, out, 2.0, 5.0, -1, true});
        if (!st.ok()) FAIL(st.error());
        REQUIRE(fs::exists(out));
        const double d = probe_duration(out);
        MESSAGE(fs::path(name).string() << " clip duration " << d << " size " << fs::file_size(out));
        // Starts at the keyframe at/before 2 s, ends at 5 s.
        CHECK(d >= 2.9);
        CHECK(d <= 5.2);
        // The h264 sample has a single keyframe, so a lossless cut must copy its whole GOP.
        CHECK(fs::file_size(out) <= fs::file_size(src) + 64 * 1024);
        fs::remove(out);
    }
}

TEST_CASE("export refuses to overwrite and validates the range") {
    const fs::path src = fs::path(DVEXO_SAMPLES_DIR) / L"h264_1080p.mp4";
    const fs::path out = out_dir() / L"exists.mkv";
    { std::ofstream(out, std::ios::binary) << "x"; }
    CHECK_FALSE(core::export_clip_lossless({src, out, 1.0, 2.0}).ok());
    CHECK(fs::file_size(out) == 1);
    fs::remove(out);
    CHECK_FALSE(core::export_clip_lossless({src, out_dir() / L"bad.mkv", 3.0, 2.0}).ok());
}
