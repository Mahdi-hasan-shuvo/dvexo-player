#pragma once
// Lossless clip export: remux [start, end] of a file into a new file without re-encoding.
// Runs a private, headless libmpv instance (no video/audio output, untimed) that demuxes the
// range and writes packets with stream-record. The start lands on a keyframe at or before
// `start` (that is what "lossless" means); plan it with clip::plan_cut first.
#include "common/result.h"

#include <atomic>
#include <filesystem>
#include <functional>

namespace dvexo::core {

struct ClipExportRequest {
    std::filesystem::path source;
    std::filesystem::path output;  // container chosen by extension (.mkv is the safe default)
    double start_s = 0.0;
    double end_s = 0.0;
    int audio_track = -1;     // mpv aid; -1 = default, 0 = none
    bool include_subs = true; // subtitle tracks only survive in .mkv
};

// Blocking: call from a worker thread. `progress` receives 0..1; `cancel` is polled.
Status export_clip_lossless(const ClipExportRequest& req, const std::function<void(double)>& progress = {},
                            const std::atomic<bool>* cancel = nullptr);

} // namespace dvexo::core
