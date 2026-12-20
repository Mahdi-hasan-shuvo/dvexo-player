#include "dupes/bk_tree.h"
#include "dupes/dhash.h"
#include "dupes/multi_index.h"
#include "test_util.h"

#include <algorithm>
#include <doctest/doctest.h>
#include <random>

using namespace dvexo;
using namespace dvexo::dupes;

static uint64_t hash_of(const BgraImage& img) {
    return dhash_bgra(img.pixels.data(), img.width, img.height, img.stride);
}

TEST_CASE("hamming") {
    CHECK(hamming(0, 0) == 0);
    CHECK(hamming(0, ~uint64_t{0}) == 64);
    CHECK(hamming(0b1011, 0b0001) == 2);
}

TEST_CASE("dhash: identical, rescaled and brightness-shifted images are close") {
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        auto base = test::synth_image(320, 180, seed);
        const uint64_t h = hash_of(base);
        CHECK(hash_of(base) == h);
        CHECK(hamming(h, hash_of(test::resize(base, 160, 90))) <= 6);
        CHECK(hamming(h, hash_of(test::resize(base, 97, 55))) <= 8);
        CHECK(hamming(h, hash_of(test::synth_image(320, 180, seed, 15))) <= 8);
    }
}

TEST_CASE("dhash: different images are far apart on average") {
    int total = 0, pairs = 0, close = 0;
    for (uint32_t a = 1; a <= 20; ++a)
        for (uint32_t b = a + 1; b <= 20; ++b) {
            const int d =
                hamming(hash_of(test::synth_image(160, 90, a)), hash_of(test::synth_image(160, 90, b)));
            total += d;
            ++pairs;
            if (d <= 10) ++close;
        }
    CHECK(total / pairs >= 20);
    CHECK(close <= pairs / 20); // < 5 % false matches at the default threshold
}

TEST_CASE("dhash: degenerate input") {
    CHECK(dhash_bgra(nullptr, 10, 10, 40) == 0);
    std::vector<uint8_t> px(4, 200);
    CHECK_NOTHROW(dhash_bgra(px.data(), 1, 1, 4)); // smaller than 9x8
    std::vector<uint8_t> flat(64 * 64 * 4, 77);
    CHECK(dhash_bgra(flat.data(), 64, 64, 256) == 0);
}

TEST_CASE("bk-tree matches brute force on random data") {
    std::mt19937_64 rng(42);
    std::vector<uint64_t> hashes(5000);
    for (auto& h : hashes)
        h = rng();
    // Plant near-duplicates so queries have hits.
    for (size_t i = 0; i < 500; ++i)
        hashes.push_back(hashes[i] ^ (uint64_t{1} << (rng() % 64)) ^ (uint64_t{1} << (rng() % 64)));
    BkTree tree;
    for (uint32_t i = 0; i < hashes.size(); ++i)
        tree.insert(hashes[i], i);
    CHECK(tree.size() == hashes.size());
    for (int q = 0; q < 200; ++q) {
        const uint64_t probe = q < 100 ? hashes[static_cast<size_t>(q) * 7] : rng();
        for (int radius : {0, 4, 10, 16}) {
            auto got = tree.query(probe, radius);
            std::vector<uint32_t> ids;
            for (auto& [id, d] : got) {
                CHECK(d == hamming(probe, hashes[id]));
                ids.push_back(id);
            }
            std::vector<uint32_t> want;
            for (uint32_t i = 0; i < hashes.size(); ++i)
                if (hamming(probe, hashes[i]) <= radius) want.push_back(i);
            std::sort(ids.begin(), ids.end());
            REQUIRE(ids == want);
        }
    }
}

TEST_CASE("multi-index hashing matches brute force on random data, all radii") {
    std::mt19937_64 rng(9);
    std::vector<uint64_t> hashes(3000);
    for (auto& h : hashes)
        h = rng();
    for (size_t i = 0; i < 300; ++i) {
        uint64_t h = hashes[i];
        for (int k = 0; k < static_cast<int>(rng() % 12); ++k)
            h ^= uint64_t{1} << (rng() % 64);
        hashes.push_back(h);
    }
    MultiIndexHash mih;
    for (uint32_t i = 0; i < hashes.size(); ++i)
        mih.insert(hashes[i], i);
    for (int q = 0; q < 150; ++q) {
        const uint64_t probe = q < 100 ? hashes[static_cast<size_t>(q) * 11] : rng();
        for (int radius : {0, 1, 3, 7, 10, 13, 20, 64}) {
            std::vector<uint32_t> ids;
            for (auto& [id, d] : mih.query(probe, radius)) {
                CHECK(d == hamming(probe, hashes[id]));
                ids.push_back(id);
            }
            std::vector<uint32_t> want;
            for (uint32_t i = 0; i < hashes.size(); ++i)
                if (hamming(probe, hashes[i]) <= radius) want.push_back(i);
            std::sort(ids.begin(), ids.end());
            REQUIRE(ids == want);
        }
    }
}
