#include "dupes/best_copy.h"
#include "dupes/similarity.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <random>

using namespace dvexo::dupes;

TEST_CASE("duration tolerance: 2 % or 2 s, whichever is larger") {
    SimilarityOptions o;
    CHECK(durations_match(10.0, 11.9, o)); // 2 s rule
    CHECK_FALSE(durations_match(10.0, 12.1, o));
    CHECK(durations_match(3600.0, 3660.0, o)); // 2 % of 3660 = 73 s
    CHECK_FALSE(durations_match(3600.0, 3700.0, o));
    CHECK_FALSE(durations_match(0.0, 0.5, o)); // unknown duration never matches
}

TEST_CASE("video distance") {
    VideoSignature a{0, 10, {1, 2, 3, 4, 5}}, b{1, 10, {1, 2, 3, 4, 5}};
    CHECK(video_distance(a, b) == 0.0);
    b.frames[0] = ~uint64_t{1}; // 64 bits flipped... minus 0
    CHECK(video_distance(a, b) == doctest::Approx(64.0 / 5));
    VideoSignature c{2, 10, {1, 2}};
    CHECK(video_distance(a, c) == 64.0);
}

static auto norm(std::vector<SimilarPair> v) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    for (auto& p : v)
        out.emplace_back(p.a, p.b);
    std::sort(out.begin(), out.end());
    return out;
}

TEST_CASE("duration-window pruning gives the same pairs as brute force") {
    std::mt19937_64 rng(7);
    std::vector<VideoSignature> sigs;
    for (uint32_t i = 0; i < 600; ++i) {
        VideoSignature s;
        s.id = i;
        s.duration_s = std::uniform_real_distribution<double>(5, 600)(rng);
        for (int f = 0; f < kSignatureFrames; ++f)
            s.frames.push_back(rng());
        sigs.push_back(s);
    }
    // Re-encodes: same frames with a few flipped bits, near-equal duration.
    for (uint32_t i = 0; i < 100; ++i) {
        VideoSignature s = sigs[i * 3];
        s.id = 600 + i;
        s.duration_s += std::uniform_real_distribution<double>(-1.5, 1.5)(rng);
        for (auto& f : s.frames)
            f ^= uint64_t{1} << (rng() % 64);
        sigs.push_back(s);
    }
    SimilarityOptions o;
    auto fast = norm(similar_video_pairs(sigs, o));
    auto slow = norm(similar_video_pairs_brute(sigs, o));
    CHECK(fast == slow);
    CHECK(fast.size() >= 100);
}

TEST_CASE("image pairs via bk-tree and grouping") {
    std::vector<std::pair<uint32_t, uint64_t>> h = {
        {0, 0xFFFF}, {1, 0xFFFE}, {2, 0xF0F0F0F0F0F0F0F0ull}, {3, 0xFFFC}, {4, 0x1234567812345678ull}};
    auto pairs = similar_image_pairs(h, 4);
    auto groups = group_pairs(pairs);
    REQUIRE(groups.size() == 1);
    CHECK(groups[0] == std::vector<uint32_t>{0, 1, 3});
}

TEST_CASE("group_pairs merges chains") {
    std::vector<SimilarPair> p = {{1, 2, 0}, {2, 3, 0}, {7, 8, 0}};
    auto g = group_pairs(p);
    REQUIRE(g.size() == 2);
    CHECK(g[0] == std::vector<uint32_t>{1, 2, 3});
    CHECK(g[1] == std::vector<uint32_t>{7, 8});
}

TEST_CASE("best copy: resolution, then bitrate, then size, then oldest") {
    auto item = [](int w, int h, int64_t br, uint64_t size, int64_t mtime) {
        GroupItem g;
        g.info.width = w;
        g.info.height = h;
        g.info.bitrate = br;
        g.file.size = size;
        g.file.mtime = mtime;
        return g;
    };
    CHECK(suggest_best({item(1280, 720, 9000, 900, 1), item(1920, 1080, 100, 10, 5)}) == 1);
    CHECK(suggest_best({item(1920, 1080, 100, 10, 1), item(1920, 1080, 200, 10, 5)}) == 1);
    CHECK(suggest_best({item(0, 0, 0, 10, 1), item(0, 0, 0, 20, 5)}) == 1);
    CHECK(suggest_best({item(0, 0, 0, 10, 9), item(0, 0, 0, 10, 3), item(0, 0, 0, 10, 4)}) == 1);
    CHECK(suggest_best({}) == 0);
}
