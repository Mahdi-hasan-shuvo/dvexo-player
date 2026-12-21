#include "worker/dupes_json.h"

#include "common/strings.h"

#include <algorithm>
#include <stdexcept>

namespace dvexo::worker {
namespace {

using nlohmann::json;

std::string u8(const std::filesystem::path& p) {
    return narrow(p.wstring());
}
std::filesystem::path from_u8(const std::string& s) {
    return std::filesystem::path(widen(s));
}

std::vector<std::filesystem::path> path_list(const json& p, const char* key) {
    std::vector<std::filesystem::path> out;
    if (p.contains(key))
        for (const auto& v : p.at(key))
            out.push_back(from_u8(v.get<std::string>()));
    return out;
}

} // namespace

int64_t filetime_to_unix_ms(int64_t ft) {
    return (ft - 116444736000000000LL) / 10000;
}

ScanParams scan_params_from_json(const json& p) {
    ScanParams s;
    auto& f = s.finder;
    f.scan.roots = path_list(p, "roots");
    if (f.scan.roots.empty()) throw std::invalid_argument("roots is empty");
    f.scan.exclude = path_list(p, "exclude");
    f.scan.include_subfolders = p.value("include_subfolders", true);
    f.scan.min_size = std::max<uint64_t>(1, p.value("min_size", uint64_t{1}));
    f.scan.videos = p.value("videos", true);
    f.scan.images = p.value("images", true);
    f.scan.audio = p.value("audio", true);
    f.scan.other = p.value("other", false);
    f.exact = p.value("exact", true);
    f.similar_videos = p.value("similar_videos", true);
    f.similar_images = p.value("similar_images", true);
    f.similarity.threshold = std::clamp(p.value("threshold", 10), 0, 64);
    f.similarity.duration_tolerance_ratio = std::clamp(p.value("duration_tolerance_ratio", 0.02), 0.0, 0.5);
    f.similarity.duration_tolerance_s = std::clamp(p.value("duration_tolerance_s", 2.0), 0.0, 600.0);
    f.hash_threads = std::clamp(p.value("hash_threads", 2), 1, 8);
    f.decode_threads = std::clamp(p.value("decode_threads", 2), 1, 8);
    f.retry_failed = p.value("retry_failed", false);
    if (p.contains("cache_path")) s.cache_path = from_u8(p.at("cache_path").get<std::string>());
    s.use_cache = p.value("use_cache", true);
    s.decode_timeout_ms = std::clamp(p.value("decode_timeout_ms", 4000), 500, 60000);
    s.exact_seek = p.value("exact_seek", true);
    return s;
}

json to_json(const dupes::Progress& p) {
    return {{"phase", dupes::to_string(p.phase)}, {"files_done", p.files_done},
            {"files_total", p.files_total},       {"bytes_done", p.bytes_done},
            {"bytes_total", p.bytes_total},       {"current_file", narrow(p.current_file)}};
}

json to_json(const dupes::FinderResult& r) {
    json groups = json::array();
    for (const auto& g : r.groups) {
        json items = json::array();
        for (const auto& it : g.items)
            items.push_back({{"path", u8(it.file.path)},
                             {"size", it.file.size},
                             {"mtime_ms", filetime_to_unix_ms(it.file.mtime)},
                             {"kind", dupes::to_string(it.file.kind)},
                             {"duration", it.info.duration_s},
                             {"width", it.info.width},
                             {"height", it.info.height},
                             {"bitrate", it.info.bitrate}});
        groups.push_back({{"match", dupes::to_string(g.match)},
                          {"distance", g.distance},
                          {"best_index", g.best_index},
                          {"items", std::move(items)}});
    }
    json skipped = json::array();
    for (const auto& s : r.skipped)
        skipped.push_back({{"path", u8(s.path)}, {"reason", s.reason}});
    return {{"cancelled", r.cancelled},
            {"groups", std::move(groups)},
            {"skipped", std::move(skipped)},
            {"stats",
             {{"files_scanned", r.stats.files_scanned},
              {"bytes_hashed", r.stats.bytes_hashed},
              {"cache_hits", r.stats.cache_hits},
              {"decoded", r.stats.decoded},
              {"decode_failed", r.stats.decode_failed},
              {"elapsed_ms", r.stats.elapsed_ms}}}};
}

json to_json(const std::vector<dupes::ActionResult>& r) {
    json out = json::array();
    for (const auto& a : r)
        out.push_back({{"path", u8(a.path)},
                       {"ok", a.ok},
                       {"error", a.error},
                       {"gone", !a.ok && a.error == "file not found"},
                       {"destination", a.destination.empty() ? std::string{} : u8(a.destination)}});
    return out;
}

} // namespace dvexo::worker
