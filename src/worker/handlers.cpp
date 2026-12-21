#include "worker/handlers.h"

#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"
#include "dupes/actions.h"
#include "dupes/duplicate_finder.h"
#include "dupes/media_cache.h"
#include "worker/dupes_json.h"
#include "worker/ipc_protocol.h"
#include "worker/pipe_io.h"

#ifdef DVEXO_HAVE_FRAMEGRAB
#include "core/frame_grabber.h"
#include "worker/mpv_frame_source.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <mutex>
#include <share.h>

#include <windows.h>

namespace dvexo::worker {

using nlohmann::json;

void send_event(PipeConnection& conn, int64_t id, std::string_view event, const json& data) {
    json msg = {{"v", kProtocolVersion}, {"id", id}, {"event", event}, {"data", data}};
    conn.write(msg.dump(-1, ' ', false, json::error_handler_t::replace));
}

json error_data(std::string_view code, const std::string& message) {
    return {{"code", code}, {"message", message}};
}

namespace {

std::filesystem::path from_u8(const std::string& s) {
    return std::filesystem::path(widen(s));
}

void run_scan(PipeConnection& conn, int64_t id, const json& params, dupes::ScanControl& control) {
    ScanParams sp = scan_params_from_json(params);
    std::unique_ptr<dupes::MediaCache> cache;
    if (sp.use_cache) {
        auto c = dupes::MediaCache::open(sp.cache_path.empty() ? dupes::MediaCache::default_path()
                                                               : sp.cache_path);
        if (c)
            cache = std::move(c.value());
        else
            log::warn("dupes: cache unavailable ({}), scanning without it", c.error());
    }
    dupes::FrameSourceFactory factory;
#ifdef DVEXO_HAVE_FRAMEGRAB
    core::GrabOptions go;
    go.max_edge = 128; // dHash needs 9x8; small frames decode and scale faster
    go.timeout_ms = sp.decode_timeout_ms;
    const bool exact_seek = sp.exact_seek;
    factory = [go, exact_seek] { return std::make_unique<MpvFrameSource>(go, exact_seek); };
#else
    sp.finder.similar_videos = false;
    sp.finder.similar_images = false;
#endif
    auto progress = [&](const dupes::Progress& p) { send_event(conn, id, evt::kProgress, to_json(p)); };
    dupes::FinderResult r = dupes::find_duplicates(sp.finder, cache.get(), factory, &control, progress);
    send_event(conn, id, evt::kResult, to_json(r));
}

void run_action(PipeConnection& conn, int64_t id, const json& params) {
    const std::string action = params.value("action", std::string{});
    std::vector<std::filesystem::path> files;
    for (const auto& p : params.at("paths"))
        files.push_back(from_u8(p.get<std::string>()));
    const auto log_file = dupes::default_action_log();
    std::vector<dupes::ActionResult> res;
    if (action == "recycle") {
        // "keep": the other copies of this file. At least one must still be on disk, or nothing is moved.
        if (const auto keep = params.find("keep"); keep != params.end()) {
            const bool found = std::ranges::any_of(*keep, [](const json& p) {
                return GetFileAttributesW(paths::long_path(from_u8(p.get<std::string>())).c_str()) != INVALID_FILE_ATTRIBUTES;
            });
            if (!found) {
                for (const auto& f : files) res.push_back({f, false, "kept, because no other copy was found on disk", {}});
                files.clear();
            }
        }
        if (!files.empty()) res = dupes::recycle_files(files, log_file);
    } else if (action == "move") {
        const std::string dest = params.value("dest", std::string{});
        if (dest.empty()) {
            send_event(conn, id, evt::kError, error_data(err::kBadRequest, "move needs dest"));
            return;
        }
        res = dupes::move_files(files, from_u8(dest), log_file);
    } else {
        // Deliberately no "delete": permanent deletion is not offered over IPC.
        send_event(conn, id, evt::kError, error_data(err::kBadRequest, "unknown action: " + action));
        return;
    }
    send_event(conn, id, evt::kResult, {{"results", to_json(res)}, {"log", narrow(log_file.wstring())}});
}

#ifdef DVEXO_HAVE_FRAMEGRAB
// One grabber for previews, kept open on the last file (scrubbing hits the same file repeatedly).
struct PreviewState {
    std::mutex mu;
    std::unique_ptr<core::FrameGrabber> grabber;
    std::filesystem::path open_path;
    int max_edge = 0;
    unsigned writes = 0;
};
PreviewState g_preview;

bool write_bmp(const std::filesystem::path& file, const core::Frame& f) {
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    const DWORD pixels = static_cast<DWORD>(f.stride) * static_cast<DWORD>(f.height);
    fh.bfType = 0x4D42; // "BM"
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + pixels;
    ih.biSize = sizeof(ih);
    ih.biWidth = f.width;
    ih.biHeight = -f.height; // top-down
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;
    ih.biSizeImage = pixels;
    const auto tmp = file.wstring() + L".tmp";
    FILE* out = _wfsopen(tmp.c_str(), L"wb", _SH_DENYWR);
    if (!out) return false;
    bool ok = fwrite(&fh, sizeof(fh), 1, out) == 1 && fwrite(&ih, sizeof(ih), 1, out) == 1 &&
              fwrite(f.bgra.data(), 1, pixels, out) == pixels;
    ok = (fclose(out) == 0) && ok;
    if (!ok || !MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool read_bmp_size(const std::filesystem::path& file, int& w, int& h) {
    FILE* in = _wfsopen(file.c_str(), L"rb", _SH_DENYNO);
    if (!in) return false;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    const bool ok = fread(&fh, sizeof(fh), 1, in) == 1 && fread(&ih, sizeof(ih), 1, in) == 1 && fh.bfType == 0x4D42;
    fclose(in);
    w = ih.biWidth;
    h = std::abs(ih.biHeight);
    return ok && w > 0 && h > 0;
}

// Deletes the oldest previews (*.bmp in our own cache folder only) until the folder is under
// 80% of `max_bytes`. `keep` is the file just written: the player is about to read it.
void prune_folder(const std::filesystem::path& dir, uint64_t max_bytes, const std::filesystem::path& keep) {
    struct Item {
        std::filesystem::file_time_type time;
        uint64_t size;
        std::filesystem::path path;
    };
    std::vector<Item> items;
    uint64_t total = 0;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        std::error_code e2;
        if (e.path().extension() != L".bmp" || !e.is_regular_file(e2)) continue;
        items.push_back({e.last_write_time(e2), e.file_size(e2), e.path()});
        total += items.back().size;
    }
    if (total <= max_bytes) return;
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.time < b.time; });
    for (const auto& it : items) {
        if (total <= max_bytes / 5 * 4) break;
        if (it.path == keep) continue;
        if (std::filesystem::remove(it.path, ec)) total -= it.size;
    }
}

void run_preview(PipeConnection& conn, int64_t id, const json& params) {
    const auto path = from_u8(params.at("path").get<std::string>());
    const double t = std::max(0.0, params.value("time", 0.0));
    const int edge = std::clamp(params.value("max_edge", 160), 32, 640);
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(paths::long_path(path).c_str(), GetFileExInfoStandard, &fa)) {
        send_event(conn, id, evt::kError, error_data(err::kFailed, "file not found"));
        return;
    }
    // Cache key: file identity + time rounded to 0.5 s + size.
    const bool exact = params.value("exact", false);
    const std::wstring key_src =
        std::format(L"{}|{}|{}|{}|{}|{}", fold_case(path.wstring()), fa.nFileSizeLow,
                    fa.ftLastWriteTime.dwLowDateTime, std::lround(t * 2), edge, exact);
    const auto dir = paths::cache_dir() / L"previews";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto out = dir / std::format(L"{:016x}.bmp", std::hash<std::wstring>{}(key_src));

    int cw = 0, ch = 0;
    if (read_bmp_size(out, cw, ch)) {  // cached: no decoder needed
        std::filesystem::last_write_time(out, std::filesystem::file_time_type::clock::now(), ec);  // LRU
        send_event(conn, id, evt::kResult, {{"file", narrow(out.wstring())}, {"width", cw}, {"height", ch}});
        return;
    }

    std::lock_guard lock(g_preview.mu);
    if (!g_preview.grabber || g_preview.max_edge != edge) {
        core::GrabOptions go;
        go.max_edge = edge;
        go.timeout_ms = 2000;
        g_preview.grabber = std::make_unique<core::FrameGrabber>(go);
        g_preview.max_edge = edge;
        g_preview.open_path.clear();
    }
    if (g_preview.open_path != path) {
        auto o = g_preview.grabber->open(path);
        if (!o) {
            g_preview.open_path.clear();
            send_event(conn, id, evt::kError, error_data(err::kFailed, o.error()));
            return;
        }
        g_preview.open_path = path;
    }
    // "exact": decode up to the requested moment (duplicate-finder thumbnails; keyframe seeks can
    // land far away on files with sparse keyframes). Seek-bar scrubbing keeps fast keyframe seeks.
    auto frame = g_preview.grabber->grab_at(t, exact);
    if (frame && !exact && core::is_mostly_black(frame.value(), 24, 0.95))
        frame = g_preview.grabber->grab_at(t, true);  // keyframe landed on an undecoded/black frame
    if (!frame) {
        g_preview.open_path.clear();
        send_event(conn, id, evt::kError, error_data(err::kFailed, frame.error()));
        return;
    }
    if (!write_bmp(out, frame.value())) {
        send_event(conn, id, evt::kError, error_data(err::kFailed, "cannot write preview"));
        return;
    }
    send_event(conn, id, evt::kResult,
               {{"file", narrow(out.wstring())}, {"width", frame->width}, {"height", frame->height}});
    // Keep the folder bounded. Checked on the first write and then every 64 writes.
    if (g_preview.writes++ % 64 == 0)
        prune_folder(dir, static_cast<uint64_t>(std::clamp(params.value("cache_mb", 200), 10, 5000)) << 20, out);
}
#endif

} // namespace

void run_job(PipeConnection& conn, int64_t id, const std::string& type, const json& params,
             dupes::ScanControl& control) {
    try {
        if (type == req::kDupesScan)
            run_scan(conn, id, params, control);
        else if (type == req::kDupesAction)
            run_action(conn, id, params);
        else if (type == req::kSeekPreview) {
#ifdef DVEXO_HAVE_FRAMEGRAB
            run_preview(conn, id, params);
#else
            send_event(conn, id, evt::kError, error_data(err::kUnsupported, "built without frame grabber"));
#endif
        }
    } catch (const std::exception& e) {
        send_event(conn, id, evt::kError, error_data(err::kBadRequest, e.what()));
    } catch (...) {  // the player waits for a final event: always send one
        send_event(conn, id, evt::kError, error_data(err::kFailed, "unexpected error"));
    }
}

} // namespace dvexo::worker
