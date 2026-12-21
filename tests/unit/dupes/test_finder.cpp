#include "dupes/duplicate_finder.h"
#include "test_util.h"

#include <atomic>
#include <doctest/doctest.h>
#include <map>
#include <set>

using namespace dvexo;
using namespace dvexo::dupes;

namespace {

struct FakeMedia {
    uint32_t seed;
    double duration;
    int w, h;
    int64_t bitrate;
    bool broken = false;
};

// Decodes nothing: frame content is synthesised from the file name's entry.
class FakeSource : public IFrameSource {
public:
    FakeSource(const std::map<std::wstring, FakeMedia>& m, std::atomic<int>& calls) : m_(m), calls_(calls) {}
    Result<MediaInfo> probe(const std::filesystem::path& file) override {
        ++calls_;
        auto it = m_.find(file.filename().wstring());
        if (it == m_.end() || it->second.broken) return Error{"corrupt"};
        return MediaInfo{it->second.duration, it->second.w, it->second.h, it->second.bitrate};
    }
    Result<BgraImage> frame_at_fraction(const std::filesystem::path& file, double fraction) override {
        const auto& fm = m_.at(file.filename().wstring());
        const auto frame_seed = fm.seed * 100 + static_cast<uint32_t>(fraction * 10);
        auto img = test::synth_image(256, 144, frame_seed);
        return test::resize(img, std::min(256, fm.w / 5), std::min(144, fm.h / 5));
    }

private:
    const std::map<std::wstring, FakeMedia>& m_;
    std::atomic<int>& calls_;
};

std::set<std::wstring> names(const DuplicateGroup& g) {
    std::set<std::wstring> s;
    for (const auto& i : g.items)
        s.insert(i.file.path.filename().wstring());
    return s;
}

} // namespace

TEST_CASE("finder: exact + similar videos + similar images, cached rescan") {
    test::TempDir tmp;
    const auto& d = tmp.path();
    std::map<std::wstring, FakeMedia> media = {
        {L"movie_1080.mp4", {5, 100.0, 1920, 1080, 8'000'000}},
        {L"movie_720.mkv", {5, 100.8, 1280, 720, 3'000'000}},
        {L"movie_720 - copy.mkv", {5, 100.8, 1280, 720, 3'000'000}},
        {L"unrelated.mp4", {9, 100.2, 1920, 1080, 8'000'000}},
        {L"same_frames_other_length.mp4", {5, 300.0, 1920, 1080, 8'000'000}},
        {L"photo.jpg", {3, 0.0, 4000, 3000, 0}},
        {L"photo_small.png", {3, 0.0, 800, 600, 0}},
        {L"other_photo.jpg", {4, 0.0, 4000, 3000, 0}},
        {L"broken.mp4", {1, 0, 0, 0, 0, true}},
    };
    // File contents only need to be distinct (except the explicit copy).
    uint32_t seed = 100;
    for (const auto& [name, _] : media)
        if (name != L"movie_720 - copy.mkv") test::write_file(d / name, test::random_bytes(4096, seed++));
    std::filesystem::copy_file(d / L"movie_720.mkv", d / L"movie_720 - copy.mkv");

    auto cache = MediaCache::open(d / L"cache.db");
    REQUIRE(cache.ok());
    std::atomic<int> calls{0};
    FrameSourceFactory factory = [&] { return std::make_unique<FakeSource>(media, calls); };

    FinderOptions o;
    o.scan.roots = {d};
    std::vector<Phase> phases;
    std::mutex mu;
    auto res = find_duplicates(o, cache.value().get(), factory, nullptr, [&](const Progress& p) {
        std::lock_guard lock(mu);
        phases.push_back(p.phase);
    });
    CHECK_FALSE(res.cancelled);
    REQUIRE(res.groups.size() == 3);

    CHECK(res.groups[0].match == MatchKind::Exact);
    CHECK(names(res.groups[0]) == std::set<std::wstring>{L"movie_720.mkv", L"movie_720 - copy.mkv"});
    CHECK(res.groups[0].items[0].info.width == 1280); // probed once, shared by the exact copies

    CHECK(res.groups[1].match == MatchKind::SimilarVideo);
    // Exact copies are represented by one member (either 720p copy) in similar groups.
    auto g1 = names(res.groups[1]);
    CHECK(g1.size() == 2);
    CHECK(g1.contains(L"movie_1080.mp4"));
    CHECK((g1.contains(L"movie_720.mkv") || g1.contains(L"movie_720 - copy.mkv")));
    CHECK(res.groups[1].items[res.groups[1].best_index].file.path.filename() == L"movie_1080.mp4");

    CHECK(res.groups[2].match == MatchKind::SimilarImage);
    CHECK(names(res.groups[2]) == std::set<std::wstring>{L"photo.jpg", L"photo_small.png"});
    CHECK(res.groups[2].items[res.groups[2].best_index].file.path.filename() == L"photo.jpg");

    CHECK(res.stats.decode_failed == 1);
    CHECK(phases.back() == Phase::Done);

    // Second scan: everything comes from the cache, the broken file is not retried.
    const int before = calls.load();
    auto res2 = find_duplicates(o, cache.value().get(), factory);
    CHECK(calls.load() == before);
    CHECK(res2.stats.decoded == 0);
    CHECK(res2.groups.size() == 3);

    // Touching a file makes only that file decode again.
    {
        HANDLE h = CreateFileW((d / L"photo.jpg").c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        FILETIME ft{};
        GetSystemTimeAsFileTime(&ft);
        ft.dwHighDateTime += 1;
        SetFileTime(h, nullptr, nullptr, &ft);
        CloseHandle(h);
    }
    auto res3 = find_duplicates(o, cache.value().get(), factory);
    CHECK(res3.stats.decoded == 1);
}

TEST_CASE("finder: works without cache and without a frame source (exact only)") {
    test::TempDir tmp;
    const std::string data = test::random_bytes(10'000, 1);
    test::write_file(tmp.path() / L"a.mp4", data);
    test::write_file(tmp.path() / L"b.mp4", data);
    FinderOptions o;
    o.scan.roots = {tmp.path()};
    auto res = find_duplicates(o, nullptr, {});
    REQUIRE(res.groups.size() == 1);
    CHECK(res.groups[0].items.size() == 2);
}

TEST_CASE("finder: cancel before start") {
    test::TempDir tmp;
    test::write_file(tmp.path() / L"a.mp4", "abc");
    ScanControl c;
    c.cancel();
    FinderOptions o;
    o.scan.roots = {tmp.path()};
    CHECK(find_duplicates(o, nullptr, {}, &c).cancelled);
}

TEST_CASE("finder: cancel in the middle of a file does not mark it as broken") {
    test::TempDir tmp;
    test::write_file(tmp.path() / L"long.mp4", "abc");
    const std::map<std::wstring, FakeMedia> media = {{L"long.mp4", {5, 100.0, 3840, 2160, 50'000'000}}};
    auto cache = MediaCache::open(tmp.path() / L"cache.db");
    REQUIRE(cache.ok());
    ScanControl c;
    int frames = 0;
    struct Stopping : FakeSource {
        Stopping(const std::map<std::wstring, FakeMedia>& m, std::atomic<int>& calls, ScanControl& ctl, int& n)
            : FakeSource(m, calls), ctl_(ctl), n_(n) {}
        Result<BgraImage> frame_at_fraction(const std::filesystem::path& f, double at) override {
            ++n_;
            ctl_.cancel();
            return FakeSource::frame_at_fraction(f, at);
        }
        ScanControl& ctl_;
        int& n_;
    };
    std::atomic<int> calls{0};
    FinderOptions o;
    o.scan.roots = {tmp.path()};
    auto res = find_duplicates(o, cache.value().get(),
                               [&] { return std::make_unique<Stopping>(media, calls, c, frames); }, &c);
    CHECK(res.cancelled);
    CHECK(frames == 1); // stopped between frames, not at the end of the file
    auto again = find_duplicates(o, cache.value().get(), [&] { return std::make_unique<FakeSource>(media, calls); });
    CHECK(again.skipped.empty());
    CHECK(again.stats.decoded == 1);
}

TEST_CASE("finder: everything in a similar group matches the copy that is kept") {
    // a - b - c is a chain: a and c are 16 bits apart, over the threshold of 10.
    test::TempDir tmp;
    static const std::map<std::wstring, std::pair<int, int>> pics = {
        {L"a.jpg", {8, 4000}}, {L"b.jpg", {16, 1000}}, {L"c.jpg", {24, 800}}};
    struct Chain : IFrameSource {
        Result<MediaInfo> probe(const std::filesystem::path& f) override {
            const int w = pics.at(f.filename().wstring()).second;
            return MediaInfo{0.0, w, w, 0};
        }
        // 9x8 cells give 8x8 bits: a cell darker than its left neighbour flips one bit.
        Result<BgraImage> frame_at_fraction(const std::filesystem::path& f, double) override {
            BgraImage img;
            img.width = 9;
            img.height = 8;
            img.stride = 36;
            const int flips = pics.at(f.filename().wstring()).first;
            for (int y = 0; y < 8; ++y) {
                int v = 100;
                for (int x = 0; x < 9; ++x) {
                    if (x > 0) v += (y * 8 + x - 1) < flips ? -10 : 10;
                    for (int k = 0; k < 4; ++k) img.pixels.push_back(static_cast<uint8_t>(k == 3 ? 255 : v));
                }
            }
            return img;
        }
    };
    uint32_t seed = 1;
    for (const auto& [name, _] : pics) test::write_file(tmp.path() / name, test::random_bytes(4096, seed++));
    FinderOptions o;
    o.scan.roots = {tmp.path()};
    auto res = find_duplicates(o, nullptr, [] { return std::make_unique<Chain>(); });
    REQUIRE(res.groups.size() == 1);
    CHECK(names(res.groups[0]) == std::set<std::wstring>{L"a.jpg", L"b.jpg"}); // c only looks like b
    CHECK(res.groups[0].items[static_cast<size_t>(res.groups[0].best_index)].file.path.filename() == L"a.jpg");
}
