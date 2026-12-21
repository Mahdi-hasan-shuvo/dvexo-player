#include "common/strings.h"
#include "common/vulkan_loader.h"
#include "core/frame_grabber.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>

#include <windows.h>

using namespace dvexo;
using namespace dvexo::core;
namespace fs = std::filesystem;

namespace {

fs::path samples() {
    return fs::path(widen(DVEXO_SAMPLES_DIR));
}

bool have_samples() {
    static const bool ok = [] {
        bool e = fs::exists(samples() / "h264_1080p.mp4");
        if (!e) std::printf("[framegrab] samples missing - run: python tools/make_samples.py\n");
        return e;
    }();
    return ok;
}

fs::path long_sample() {
    fs::path d = samples();
    for (int i = 0; i < 4; ++i)
        d /= L"long_" + std::wstring(60, L'd') + L"_" + std::to_wstring(i);
    return d / (L"long_path_video_" + std::wstring(20, L'x') + L".webm");
}

struct Timer {
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    double ms() const {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
};

void check_frame(const Frame& f, int max_edge) {
    CHECK(f.width > 0);
    CHECK(f.height > 0);
    CHECK(std::max(f.width, f.height) <= max_edge);
    CHECK(f.stride == f.width * 4);
    CHECK(f.bgra.size() == static_cast<size_t>(f.stride) * f.height);
    CHECK(f.bgra[3] == 255);
}

} // namespace

TEST_CASE("Vulkan loader: system copy first, bundled copy when asked") {
    REQUIRE(ensure_vulkan_loader());
    wchar_t p[MAX_PATH]{};
    REQUIRE(GetModuleFileNameW(GetModuleHandleW(L"vulkan-1.dll"), p, MAX_PATH) > 0);
    const std::wstring path = p;
    const bool bundled = path.ends_with(L"\\vulkan\\vulkan-1.dll");
    wchar_t v[4];
    if (GetEnvironmentVariableW(L"DVEXO_BUNDLED_VULKAN", v, 4) > 0) CHECK(bundled);
    MESSAGE("vulkan-1.dll: " << narrow(path));
}

TEST_CASE("black-frame heuristics") {
    Frame f;
    f.width = 64;
    f.height = 32;
    f.stride = 256;
    f.bgra.assign(static_cast<size_t>(f.stride) * f.height, 0);
    CHECK(is_mostly_black(f));
    CHECK(mean_luma(f) == doctest::Approx(0.0));
    for (size_t i = 0; i < f.bgra.size(); ++i)
        f.bgra[i] = 200;
    CHECK_FALSE(is_mostly_black(f));
    CHECK(mean_luma(f) > 150);
    CHECK_FALSE(is_mostly_black(Frame{})); // empty frame is not "black", it's nothing
}

TEST_CASE("probe and grab h264 1080p") {
    if (!have_samples()) return;
    FrameGrabber g({.max_edge = 256});
    Timer t;
    auto p = g.open(samples() / "h264_1080p.mp4");
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    MESSAGE("open ms: " << t.ms());
    CHECK(p->duration_s == doctest::Approx(3.0).epsilon(0.1));
    CHECK(p->width == 1920);
    CHECK(p->height == 1080);
    CHECK(p->fps == doctest::Approx(30.0));
    CHECK(p->bitrate > 0);
    CHECK(p->has_video);
    CHECK(p->has_audio);

    // This sample has a single keyframe (at the black opening), so only an exact
    // seek can reach a later frame.
    auto k = g.grab_at_fraction(0.5);
    REQUIRE(k.ok());
    CHECK(is_mostly_black(k.value()));
    Timer t2;
    auto f = g.grab_at_fraction(0.5, true);
    REQUIRE_MESSAGE(f.ok(), (f.ok() ? "" : f.error()));
    MESSAGE("grab ms: " << t2.ms());
    check_frame(f.value(), 256);
    CHECK(f->width == 256);
    CHECK(f->height == 144);
    CHECK_FALSE(is_mostly_black(f.value()));

    auto f0 = g.grab_at(0); // fade-in from black: first frame is dark
    REQUIRE(f0.ok());
    CHECK(is_mostly_black(f0.value()));
    auto rep = g.grab_representative();
    REQUIRE(rep.ok());
    CHECK_FALSE(is_mostly_black(rep.value()));

    Timer t3; // second open reuses the mpv core
    auto again = g.open(samples() / "h264_1080p.mp4");
    REQUIRE_MESSAGE(again.ok(), (again.ok() ? "" : again.error()));
    MESSAGE("re-open ms (warm core): " << t3.ms());
    Timer t4;
    FrameGrabber g2({.max_edge = 256});
    REQUIRE(g2.open(samples() / "h264_1080p.mp4").ok());
    REQUIRE(g2.grab_representative().ok());
    MESSAGE("new grabber open+representative ms: " << t4.ms());
}

TEST_CASE("hevc mkv, vp9 webm, png still") {
    if (!have_samples()) return;
    FrameGrabber g({.max_edge = 320});
    for (auto name : {L"hevc_720p.mkv", L"vp9_480p.webm"}) {
        CAPTURE(narrow(name));
        auto p = g.open(samples() / name);
        REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
        CHECK(p->has_video);
        CHECK(p->duration_s > 2.5);
        auto f = g.grab_representative();
        REQUIRE_MESSAGE(f.ok(), (f.ok() ? "" : f.error()));
        check_frame(f.value(), 320);
        CHECK_FALSE(is_mostly_black(f.value()));
    }
    auto p = g.open(samples() / "still.png");
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    CHECK(p->has_video);
    CHECK(p->duration_s == 0.0);
    CHECK(p->width == 640);
    auto f = g.grab_representative();
    REQUIRE_MESSAGE(f.ok(), (f.ok() ? "" : f.error()));
    CHECK(f->width == 320);
    CHECK(f->height == 180);
}

TEST_CASE("audio-only has no frame") {
    if (!have_samples()) return;
    FrameGrabber g;
    auto p = g.open(samples() / "audio_only.m4a");
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    CHECK_FALSE(p->has_video);
    CHECK(p->has_audio);
    CHECK(p->duration_s > 2.5);
    CHECK_FALSE(g.grab_at_fraction(0.1).ok());
}

TEST_CASE("black opening falls back to a later frame") {
    if (!have_samples()) return;
    FrameGrabber g({.max_edge = 256});
    auto p = g.open(samples() / "black_start.mp4");
    REQUIRE(p.ok());
    CHECK(p->width == 360);
    CHECK(p->height == 640);
    auto at10 = g.grab_at_fraction(0.1);
    REQUIRE(at10.ok());
    CHECK(is_mostly_black(at10.value()));
    auto rep = g.grab_representative(0.1);
    REQUIRE(rep.ok());
    CHECK_FALSE(is_mostly_black(rep.value()));
    CHECK(rep->width == 144);
    CHECK(rep->height == 256);
}

TEST_CASE("bad files fail fast") {
    if (!have_samples()) return;
    FrameGrabber g({.timeout_ms = 3000});
    for (auto name : {L"zero_byte.mp4", L"corrupt_random.mp4", L"corrupt_header.mkv",
                      L"corrupt_truncated.mp4", L"does_not_exist.mp4"}) {
        CAPTURE(narrow(name));
        Timer t;
        auto p = g.open(samples() / name);
        Result<Frame> f = Error{"not opened"};
        if (p.ok()) f = g.grab_representative(); // a truncated file may still open
        double ms = t.ms();
        MESSAGE(narrow(name) << ": open=" << (p.ok() ? "ok" : p.error())
                             << " grab=" << (f.ok() ? "ok" : f.error()) << " in " << ms << " ms");
        CHECK(ms < 5000);
        if (std::wstring(name) != L"corrupt_truncated.mp4" && std::wstring(name) != L"corrupt_header.mkv") {
            CHECK_FALSE(p.ok());
        }
    }
    // The grabber still works after failures.
    auto p = g.open(samples() / "vp9_480p.webm");
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    CHECK(g.grab_representative().ok());
}

TEST_CASE("Bangla file name") {
    if (!have_samples()) return;
    FrameGrabber g;
    auto p = g.open(samples() / L"\u09AC\u09BE\u0982\u09B2\u09BE \u09AD\u09BF\u09A1\u09BF\u0993.mp4");
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    CHECK(p->width == 1920);
    CHECK(g.grab_representative().ok());
}

TEST_CASE("long path (> MAX_PATH)") {
    if (!have_samples()) return;
    fs::path lp = long_sample();
    REQUIRE(lp.wstring().size() > 260);
    FrameGrabber g;
    auto p = g.open(lp);
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    CHECK(p->width == 854);
    auto f = g.grab_representative();
    REQUIRE_MESSAGE(f.ok(), (f.ok() ? "" : f.error()));
    CHECK_FALSE(is_mostly_black(f.value()));
}

namespace {
class MemSource final : public ByteSource {
public:
    explicit MemSource(std::vector<char> d) : d_(std::move(d)) {}
    int64_t read_at(uint64_t off, void* buf, uint64_t n) override {
        if (off >= d_.size()) return 0;
        uint64_t k = std::min<uint64_t>(n, d_.size() - off);
        std::memcpy(buf, d_.data() + off, k);
        return static_cast<int64_t>(k);
    }
    int64_t size() override { return static_cast<int64_t>(d_.size()); }

private:
    std::vector<char> d_;
};
} // namespace

TEST_CASE("open_source reads through a ByteSource") {
    if (!have_samples()) return;
    std::ifstream in(samples() / "h264_1080p.mp4", std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(in)), {});
    FrameGrabber g({.max_edge = 128});
    auto p = g.open_source(std::make_shared<MemSource>(std::move(data)), "clip.mp4");
    REQUIRE_MESSAGE(p.ok(), (p.ok() ? "" : p.error()));
    CHECK(p->width == 1920);
    auto f = g.grab_representative();
    REQUIRE(f.ok());
    CHECK(f->width == 128);
    CHECK(f->height == 72);
    CHECK_FALSE(g.open_source(std::make_shared<MemSource>(std::vector<char>{}), "x.mp4").ok());
}
