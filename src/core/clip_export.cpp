#include "core/clip_export.h"

#include "common/log.h"
#include "common/strings.h"
#include "common/vulkan_loader.h"

#include <mpv/client.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <string>

namespace dvexo::core {

Status export_clip_lossless(const ClipExportRequest& req, const std::function<void(double)>& progress,
                            const std::atomic<bool>* cancel) {
    if (!(req.end_s > req.start_s)) return Error{"Clip end must be after its start."};
    std::error_code ec;
    if (std::filesystem::exists(req.output, ec)) return Error{"Output file already exists."};

    ensure_vulkan_loader();
    mpv_handle* mpv = mpv_create();
    if (!mpv) return Error{"Could not start the media engine."};
    auto opt = [&](const char* k, const std::string& v) { mpv_set_option_string(mpv, k, v.c_str()); };
    opt("config", "no");
    opt("terminal", "no");
    opt("vo", "null");
    opt("ao", "null");
    opt("untimed", "yes");          // demux as fast as possible
    opt("hwdec", "no");
    opt("audio-display", "no");
    opt("sid", req.include_subs ? "auto" : "no");
    opt("aid", req.audio_track < 0 ? "auto" : req.audio_track == 0 ? "no" : std::to_string(req.audio_track));
    opt("start", std::format("{:.3f}", req.start_s));
    opt("end", std::format("{:.3f}", req.end_s));
    opt("hr-seek", "no");  // seek to the keyframe before start: that frame is where the copy begins
    // stream-record copies packets as the demuxer reads them: keep read-ahead minimal so the
    // file stops close to `end` instead of including the whole demuxer cache.
    opt("cache", "no");
    opt("demuxer-readahead-secs", "0");
    opt("demuxer-max-bytes", "2MiB");
    opt("demuxer-max-back-bytes", "0");
    opt("keep-open", "no");
    opt("idle", "no");
    opt("stream-record", narrow(req.output.wstring()));
    if (mpv_initialize(mpv) < 0) {
        mpv_terminate_destroy(mpv);
        return Error{"Could not start the media engine."};
    }
    const std::string src = narrow(req.source.wstring());
    const char* cmd[] = {"loadfile", src.c_str(), nullptr};
    mpv_command(mpv, cmd);
    mpv_observe_property(mpv, 1, "time-pos", MPV_FORMAT_DOUBLE);

    Status result = ok_status();
    bool done = false;
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(30 + static_cast<int>((req.end_s - req.start_s) * 2));
    while (!done) {
        if (std::chrono::steady_clock::now() > deadline) {
            result = Error{"Export timed out."};
            break;
        }
        if (cancel && cancel->load()) {
            result = Error{"Cancelled."};
            break;
        }
        mpv_event* ev = mpv_wait_event(mpv, 0.25);
        switch (ev->event_id) {
        case MPV_EVENT_PROPERTY_CHANGE: {
            auto* p = static_cast<mpv_event_property*>(ev->data);
            if (progress && p->format == MPV_FORMAT_DOUBLE) {
                const double t = *static_cast<double*>(p->data);
                progress(std::clamp((t - req.start_s) / (req.end_s - req.start_s), 0.0, 1.0));
            }
            break;
        }
        case MPV_EVENT_END_FILE: {
            auto* e = static_cast<mpv_event_end_file*>(ev->data);
            if (e->reason == MPV_END_FILE_REASON_ERROR)
                result = Error{std::string("Export failed: ") + mpv_error_string(e->error)};
            done = true;
            break;
        }
        case MPV_EVENT_SHUTDOWN: done = true; break;
        default: break;
        }
    }
    mpv_terminate_destroy(mpv);  // flushes and closes the recorded file
    if (!result) std::filesystem::remove(req.output, ec);
    else if (!std::filesystem::exists(req.output, ec) || std::filesystem::file_size(req.output, ec) == 0) {
        std::filesystem::remove(req.output, ec);
        result = Error{"Nothing was written (the format may not support stream copy)."};
    }
    if (progress && result) progress(1.0);
    return result;
}

} // namespace dvexo::core
