#include "dupes/duplicate_finder.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/strings.h"
#include "dupes/best_copy.h"
#include "dupes/dhash.h"
#include "dupes/hashing.h"
#include "dupes/parallel.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>

namespace dvexo::dupes {
namespace {

// Rate-limits progress callbacks (~10 per second) across threads.
class Reporter {
public:
    explicit Reporter(const ProgressFn& fn) : fn_(fn) {}
    void report(const Progress& p, bool force = false) {
        if (!fn_) return;
        const int64_t now = now_ms();
        int64_t last = last_.load(std::memory_order_relaxed);
        if (!force && now - last < 100) return;
        if (!force && !last_.compare_exchange_strong(last, now)) return;
        if (force) last_.store(now);
        std::lock_guard lock(mu_);
        fn_(p);
    }

private:
    const ProgressFn& fn_;
    std::atomic<int64_t> last_{0};
    std::mutex mu_;
};

bool keep_going(ScanControl* c) {
    return !c || c->checkpoint();
}

struct PerceptualData {
    bool ok = false;
    MediaInfo info;
    std::vector<uint64_t> dhashes;
};

} // namespace

std::vector<std::vector<size_t>> find_exact_groups(const std::vector<FileEntry>& files, MediaCache* cache,
                                                   int threads, ScanControl* control,
                                                   const ProgressFn& progress, std::vector<ScanSkip>* skipped,
                                                   FinderStats* stats) {
    Reporter rep(progress);
    std::mutex mu; // guards skipped/stats
    auto skip = [&](const FileEntry& f, const std::string& why) {
        std::lock_guard lock(mu);
        if (skipped) skipped->push_back({f.path, why});
    };

    // 1. Same size and same extension family.
    std::map<std::pair<uint64_t, MediaKind>, std::vector<size_t>> by_size;
    for (size_t i = 0; i < files.size(); ++i)
        by_size[{files[i].size, files[i].kind}].push_back(i);
    std::vector<std::vector<size_t>> candidates;
    for (auto& [_, v] : by_size)
        if (v.size() > 1) candidates.push_back(std::move(v));

    // 2. Quick hash (first + last 64 KB).
    std::vector<size_t> flat;
    for (const auto& g : candidates)
        flat.insert(flat.end(), g.begin(), g.end());
    std::vector<std::optional<uint64_t>> quick(files.size());
    std::atomic<uint64_t> done{0};
    detail::parallel_for(flat.size(), threads, [&](size_t, size_t k) {
        if (control && control->cancelled()) return;
        const size_t i = flat[k];
        const FileEntry& f = files[i];
        if (cache) {
            if (auto rec = cache->get(f); rec && rec->quick_hash) {
                quick[i] = rec->quick_hash;
                if (stats) {
                    std::lock_guard lock(mu);
                    ++stats->cache_hits;
                }
            }
        }
        if (!quick[i]) {
            if (!keep_going(control)) return;
            auto h = quick_hash(f.path);
            if (!h) {
                skip(f, h.error());
            } else {
                quick[i] = h.value();
                if (cache) cache->put_quick_hash(f, h.value());
            }
        }
        Progress p;
        p.phase = Phase::QuickHash;
        p.files_done = done.fetch_add(1) + 1;
        p.files_total = flat.size();
        p.current_file = f.path.wstring();
        rep.report(p);
    });
    if (control && control->cancelled()) return {};

    std::vector<std::vector<size_t>> survivors;
    for (const auto& g : candidates) {
        std::map<uint64_t, std::vector<size_t>> sub;
        for (size_t i : g)
            if (quick[i]) sub[*quick[i]].push_back(i);
        for (auto& [_, v] : sub)
            if (v.size() > 1) survivors.push_back(std::move(v));
    }

    // 3. Full XXH3-128, only inside surviving groups.
    flat.clear();
    uint64_t bytes_total = 0;
    for (const auto& g : survivors)
        for (size_t i : g) {
            flat.push_back(i);
            bytes_total += files[i].size;
        }
    std::vector<std::optional<Hash128>> full(files.size());
    std::atomic<uint64_t> bytes{0};
    done = 0;
    detail::parallel_for(flat.size(), threads, [&](size_t, size_t k) {
        if (control && control->cancelled()) return;
        const size_t i = flat[k];
        const FileEntry& f = files[i];
        if (cache) {
            if (auto rec = cache->get(f); rec && rec->full_hash) {
                full[i] = rec->full_hash;
                bytes.fetch_add(f.size);
                if (stats) {
                    std::lock_guard lock(mu);
                    ++stats->cache_hits;
                }
            }
        }
        if (!full[i]) {
            auto h = full_hash(f.path, control, &bytes);
            if (!h) {
                if (h.error() != "cancelled") skip(f, h.error());
            } else {
                full[i] = h.value();
                if (cache) cache->put_full_hash(f, h.value());
                if (stats) {
                    std::lock_guard lock(mu);
                    stats->bytes_hashed += f.size;
                }
            }
        }
        Progress p;
        p.phase = Phase::FullHash;
        p.files_done = done.fetch_add(1) + 1;
        p.files_total = flat.size();
        p.bytes_done = bytes.load();
        p.bytes_total = bytes_total;
        p.current_file = f.path.wstring();
        rep.report(p);
    });
    if (control && control->cancelled()) return {};

    std::vector<std::vector<size_t>> out;
    for (const auto& g : survivors) {
        std::map<Hash128, std::vector<size_t>> sub;
        for (size_t i : g)
            if (full[i]) sub[*full[i]].push_back(i);
        for (auto& [_, v] : sub)
            if (v.size() > 1) out.push_back(std::move(v));
    }
    return out;
}

FinderResult find_duplicates(const FinderOptions& options, MediaCache* cache,
                             const FrameSourceFactory& frames, ScanControl* control,
                             const ProgressFn& progress) {
    const int64_t t0 = now_ms();
    FinderResult res;
    Reporter rep(progress);

    ScanListing listing = enumerate_files(options.scan, control, progress);
    res.skipped = std::move(listing.skipped);
    const std::vector<FileEntry>& files = listing.files;
    res.stats.files_scanned = files.size();
    {
        Progress p;
        p.phase = Phase::Enumerate;
        p.files_done = files.size();
        p.files_total = files.size();
        rep.report(p, true);
    }
    if (listing.cancelled || (control && control->cancelled())) {
        res.cancelled = true;
        return res;
    }

    // Exact groups.
    std::vector<std::vector<size_t>> exact;
    if (options.exact) {
        exact = find_exact_groups(files, cache, options.hash_threads, control, progress, &res.skipped,
                                  &res.stats);
        if (control && control->cancelled()) {
            res.cancelled = true;
            return res;
        }
    }
    // Exact copies beyond the first are not decoded again: their representative stands for them.
    std::vector<bool> redundant(files.size(), false);
    std::vector<int> exact_group_of(files.size(), -1);
    for (size_t g = 0; g < exact.size(); ++g)
        for (size_t k = 0; k < exact[g].size(); ++k) {
            exact_group_of[exact[g][k]] = static_cast<int>(g);
            if (k > 0) redundant[exact[g][k]] = true;
        }

    // Perceptual data (also gives resolution/bitrate for best-copy on exact groups).
    std::vector<PerceptualData> pdata(files.size());
    std::vector<size_t> todo;
    for (size_t i = 0; i < files.size(); ++i) {
        if (redundant[i]) continue;
        const MediaKind k = files[i].kind;
        const bool want = (k == MediaKind::Video && options.similar_videos) ||
                          (k == MediaKind::Image && options.similar_images) ||
                          (exact_group_of[i] >= 0 && k != MediaKind::Other);
        if (want) todo.push_back(i);
    }
    if (frames && !todo.empty()) {
        std::vector<std::unique_ptr<IFrameSource>> sources(
            static_cast<size_t>(std::max(options.decode_threads, 1)));
        std::atomic<uint64_t> done{0};
        std::mutex mu;
        detail::parallel_for(todo.size(), options.decode_threads, [&](size_t worker, size_t k) {
            if (!keep_going(control)) return;
            const size_t i = todo[k];
            const FileEntry& f = files[i];
            PerceptualData& out = pdata[i];
            const size_t want_frames = f.kind == MediaKind::Video ? kSignatureFrames : 1;
            bool need_decode = true;
            if (cache) {
                if (auto rec = cache->get(f)) {
                    if (rec->perceptual_state == PerceptualState::Ok &&
                        rec->perceptual_type == PerceptualType::DHash64 &&
                        (rec->dhashes.size() == want_frames || f.kind == MediaKind::Audio)) {
                        out.ok = true;
                        out.info = rec->info;
                        out.dhashes = rec->dhashes;
                        need_decode = false;
                        std::lock_guard lock(mu);
                        ++res.stats.cache_hits;
                    } else if (!options.retry_failed &&
                               (rec->perceptual_state == PerceptualState::Failed ||
                                rec->perceptual_state == PerceptualState::Attempting)) {
                        need_decode = false;
                        if (rec->perceptual_state == PerceptualState::Attempting)
                            cache->set_perceptual_state(f, PerceptualState::Failed);
                        std::lock_guard lock(mu);
                        ++res.stats.decode_failed;
                        res.skipped.push_back({f.path, rec->perceptual_state == PerceptualState::Attempting
                                                           ? "decoder crashed on this file earlier"
                                                           : "could not be decoded earlier"});
                    }
                }
            }
            if (need_decode) {
                auto& src = sources[worker];
                if (!src) src = frames();
                std::string err;
                bool stopped = false;
                if (!src) {
                    err = "no frame source";
                } else {
                    if (cache) cache->set_perceptual_state(f, PerceptualState::Attempting);
                    auto probe = src->probe(f.path);
                    if (!probe) {
                        err = probe.error();
                    } else {
                        out.info = probe.value();
                        if (f.kind == MediaKind::Video || f.kind == MediaKind::Image) {
                            if (f.kind == MediaKind::Video && out.info.duration_s <= 0.0) {
                                err = "unknown duration";
                            }
                            for (size_t fi = 0; fi < want_frames && err.empty(); ++fi) {
                                // A 4K file takes seconds: pause and cancel must not wait for all of it.
                                if (control && !control->checkpoint()) {
                                    stopped = true;
                                    break;
                                }
                                const double frac =
                                    f.kind == MediaKind::Video ? kSignatureFractions[fi] : 0.0;
                                auto img = src->frame_at_fraction(f.path, frac);
                                if (!img) {
                                    err = img.error();
                                    break;
                                }
                                out.dhashes.push_back(
                                    dhash_bgra(img->pixels.data(), img->width, img->height, img->stride));
                            }
                        }
                    }
                }
                if (stopped) {  // cancelled, not broken: the next scan tries this file again
                    if (cache) cache->set_perceptual_state(f, PerceptualState::None);
                    return;
                }
                std::lock_guard lock(mu);
                if (err.empty()) {
                    out.ok = true;
                    ++res.stats.decoded;
                    if (cache) cache->put_perceptual(f, out.info, out.dhashes);
                } else {
                    out = PerceptualData{};
                    ++res.stats.decode_failed;
                    res.skipped.push_back({f.path, "decode: " + err});
                    if (cache) cache->set_perceptual_state(f, PerceptualState::Failed);
                }
            }
            Progress p;
            p.phase = Phase::Perceptual;
            p.files_done = done.fetch_add(1) + 1;
            p.files_total = todo.size();
            p.current_file = f.path.wstring();
            rep.report(p);
        });
        if (control && control->cancelled()) {
            res.cancelled = true;
            return res;
        }
    }

    {
        Progress p;
        p.phase = Phase::Grouping;
        rep.report(p, true);
    }
    auto make_item = [&](size_t i, const MediaInfo& info) { return GroupItem{files[i], info}; };

    for (const auto& g : exact) {
        DuplicateGroup dg;
        dg.match = MatchKind::Exact;
        const MediaInfo info = pdata[g[0]].ok ? pdata[g[0]].info : MediaInfo{}; // same bytes, same info
        for (size_t i : g)
            dg.items.push_back(make_item(i, info));
        dg.best_index = suggest_best(dg.items);
        res.groups.push_back(std::move(dg));
    }

    // Pairs chain: A looks like B and B like C, while A and C are different pictures. Everything offered for
    // deletion must match the copy that stays, so a chain is split around its best copies.
    auto add_similar = [&](const std::vector<SimilarPair>& pairs, MatchKind kind) {
        std::map<std::pair<uint32_t, uint32_t>, double> dist;
        for (const auto& p : pairs) dist[std::minmax(p.a, p.b)] = p.distance;
        for (auto rest : group_pairs(pairs)) {
            while (rest.size() > 1) {
                std::vector<GroupItem> items;
                for (uint32_t id : rest) items.push_back(make_item(id, pdata[id].info));
                const uint32_t best = rest[static_cast<size_t>(suggest_best(items))];
                DuplicateGroup dg;
                dg.match = kind;
                double sum = 0;
                std::vector<uint32_t> others;
                for (size_t k = 0; k < rest.size(); ++k) {
                    const auto it = dist.find(std::minmax(rest[k], best));
                    if (rest[k] != best && it == dist.end()) {
                        others.push_back(rest[k]);
                        continue;
                    }
                    if (rest[k] == best) dg.best_index = static_cast<decltype(dg.best_index)>(dg.items.size());
                    else sum += it->second;
                    dg.items.push_back(std::move(items[k]));
                }
                if (dg.items.size() > 1) {
                    dg.distance = sum / static_cast<double>(dg.items.size() - 1);
                    res.groups.push_back(std::move(dg));
                }
                rest = std::move(others);
            }
        }
    };

    if (options.similar_videos) {
        std::vector<VideoSignature> sigs;
        for (size_t i = 0; i < files.size(); ++i)
            if (files[i].kind == MediaKind::Video && pdata[i].ok &&
                pdata[i].dhashes.size() == kSignatureFrames)
                sigs.push_back({static_cast<uint32_t>(i), pdata[i].info.duration_s, pdata[i].dhashes});
        add_similar(similar_video_pairs(std::move(sigs), options.similarity), MatchKind::SimilarVideo);
    }
    if (options.similar_images) {
        std::vector<std::pair<uint32_t, uint64_t>> hashes;
        for (size_t i = 0; i < files.size(); ++i)
            // dHash 0 means a flat image (solid colour): every flat image would match every other.
            if (files[i].kind == MediaKind::Image && pdata[i].ok && pdata[i].dhashes.size() == 1 &&
                pdata[i].dhashes[0] != 0)
                hashes.emplace_back(static_cast<uint32_t>(i), pdata[i].dhashes[0]);
        add_similar(similar_image_pairs(hashes, options.similarity.threshold), MatchKind::SimilarImage);
    }

    res.stats.elapsed_ms = now_ms() - t0;
    Progress p;
    p.phase = Phase::Done;
    p.files_done = p.files_total = files.size();
    rep.report(p, true);
    log::info("dupes: {} files, {} groups, {} skipped, {} ms", files.size(), res.groups.size(),
              res.skipped.size(), res.stats.elapsed_ms);
    return res;
}

} // namespace dvexo::dupes
