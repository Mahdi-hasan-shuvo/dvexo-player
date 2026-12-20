// Duplicate-finder micro benchmarks. Prints one line per measurement.
//   bench_dupes.exe [hash_mb=256]
// Hashing is measured on a temp file just written, so it is usually served from
// the OS file cache: it measures CPU + read-path cost, not the disk.
#include "common/clock.h"
#include "dupes/bk_tree.h"
#include "dupes/dhash.h"
#include "dupes/hashing.h"
#include "dupes/multi_index.h"
#include "dupes/similarity.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

using namespace dvexo;
using namespace dvexo::dupes;

int main(int argc, char** argv) {
    const int mb = argc > 1 ? std::max(1, std::atoi(argv[1])) : 256;
    std::mt19937_64 rng(1);

    // --- hashing ---
    const auto file = std::filesystem::temp_directory_path() / L"dvexo_bench_hash.bin";
    {
        std::ofstream f(file, std::ios::binary);
        std::vector<uint64_t> chunk(1 << 17); // 1 MB
        for (int i = 0; i < mb; ++i) {
            for (auto& v : chunk)
                v = rng();
            f.write(reinterpret_cast<const char*>(chunk.data()),
                    static_cast<std::streamsize>(chunk.size() * 8));
        }
    }
    int64_t t = now_ms();
    for (int i = 0; i < 100; ++i)
        (void)quick_hash(file);
    std::printf("quick_hash (2x64 KB) x100: %lld ms\n", static_cast<long long>(now_ms() - t));
    t = now_ms();
    auto h = full_hash(file);
    const int64_t ms = std::max<int64_t>(1, now_ms() - t);
    std::printf("full_hash XXH3-128 %d MB: %lld ms (%.0f MB/s)%s\n", mb, static_cast<long long>(ms),
                mb * 1000.0 / static_cast<double>(ms), h.ok() ? "" : " FAILED");
    std::error_code ec;
    std::filesystem::remove(file, ec);

    // --- BK-tree over 50k random hashes ---
    std::vector<uint64_t> hashes(50'000);
    for (auto& x : hashes)
        x = rng();
    t = now_ms();
    BkTree tree;
    for (uint32_t i = 0; i < hashes.size(); ++i)
        tree.insert(hashes[i], i);
    std::printf("bk_tree insert 50k: %lld ms\n", static_cast<long long>(now_ms() - t));
    for (int radius : {4, 10}) {
        t = now_ms();
        size_t hits = 0;
        for (int q = 0; q < 1000; ++q)
            hits += tree.query(hashes[static_cast<size_t>(q) * 37], radius).size();
        std::printf("bk_tree 1000 queries r=%d: %lld ms (%zu hits)\n", radius,
                    static_cast<long long>(now_ms() - t), hits);
    }
    t = now_ms();
    MultiIndexHash mih;
    for (uint32_t i = 0; i < hashes.size(); ++i)
        mih.insert(hashes[i], i);
    std::printf("multi_index insert 50k: %lld ms\n", static_cast<long long>(now_ms() - t));
    for (int radius : {4, 10}) {
        t = now_ms();
        size_t hits = 0;
        for (int q = 0; q < 1000; ++q)
            hits += mih.query(hashes[static_cast<size_t>(q) * 37], radius).size();
        std::printf("multi_index 1000 queries r=%d: %lld ms (%zu hits)\n", radius,
                    static_cast<long long>(now_ms() - t), hits);
    }
    t = now_ms();
    std::vector<std::pair<uint32_t, uint64_t>> img;
    for (uint32_t i = 0; i < hashes.size(); ++i)
        img.emplace_back(i, hashes[i]);
    auto pairs = similar_image_pairs(img, 10);
    std::printf("similar_image_pairs 50k (all-vs-all via multi-index, r=10): %lld ms (%zu pairs)\n",
                static_cast<long long>(now_ms() - t), pairs.size());

    t = now_ms();
    size_t brute_pairs = 0;
    for (size_t i = 0; i < hashes.size(); ++i)
        for (size_t j = i + 1; j < hashes.size(); ++j)
            brute_pairs += hamming(hashes[i], hashes[j]) <= 10;
    std::printf("brute-force all-vs-all 50k (r=10, reference): %lld ms (%zu pairs)\n",
                static_cast<long long>(now_ms() - t), brute_pairs);

    // --- video signatures: duration-window pruning on 20k videos ---
    std::vector<VideoSignature> sigs(20'000);
    std::uniform_real_distribution<double> dur(10, 7200);
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        sigs[i].id = i;
        sigs[i].duration_s = dur(rng);
        for (int f = 0; f < kSignatureFrames; ++f)
            sigs[i].frames.push_back(rng());
    }
    t = now_ms();
    auto vp = similar_video_pairs(sigs, SimilarityOptions{});
    std::printf("similar_video_pairs 20k: %lld ms (%zu pairs)\n", static_cast<long long>(now_ms() - t),
                vp.size());

    // --- dHash ---
    std::vector<uint8_t> frame(128 * 72 * 4);
    for (auto& b : frame)
        b = static_cast<uint8_t>(rng());
    t = now_ms();
    uint64_t acc = 0;
    for (int i = 0; i < 10'000; ++i)
        acc ^= dhash_bgra(frame.data(), 128, 72, 128 * 4);
    std::printf("dhash 128x72 x10000: %lld ms (%llx)\n", static_cast<long long>(now_ms() - t),
                static_cast<unsigned long long>(acc));
    return 0;
}
