#pragma once
// FrameGrabber: decode single frames from a media file into BGRA memory using
// libmpv's software render API (no window, no GPU). Used by worker.exe (duplicate
// finder, seek previews) and thumbhost.dll (Explorer thumbnails).
//
// Not thread-safe per instance; create one per thread. Every call is bounded by
// the timeout passed to open(); a hung decode returns an error instead of blocking.
#include "common/result.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace dvexo::core {

struct Frame {
    int width = 0;   // pixels
    int height = 0;  // pixels
    int stride = 0;  // bytes per row (width * 4)
    std::vector<uint8_t> bgra;  // premultiplied BGRA, top-down
};

struct MediaProbe {
    double duration_s = 0.0;  // 0 if unknown (e.g. still image)
    int width = 0;
    int height = 0;
    double fps = 0.0;
    int64_t bitrate = 0;  // bits/s, 0 if unknown
    bool has_video = false;
    bool has_audio = false;
};

struct GrabOptions {
    int max_edge = 256;        // longest side of the output frame; aspect preserved
    int timeout_ms = 4000;     // per open() / grab() call
    bool hwdec = false;        // software decode is safer in helper processes
};

class FrameGrabber {
public:
    explicit FrameGrabber(GrabOptions options = {});
    ~FrameGrabber();
    FrameGrabber(const FrameGrabber&) = delete;
    FrameGrabber& operator=(const FrameGrabber&) = delete;

    // Opens the file and reads basic stream info. Fails fast on corrupt/zero-byte files.
    Result<MediaProbe> open(const std::filesystem::path& file);

    // Frame at an absolute time (seconds) of the opened file, keyframe-accurate ("fast") seek.
    Result<Frame> grab_at(double seconds);

    // Frame at a fraction of the duration (0..1). Uses `seconds` 0 when duration unknown.
    Result<Frame> grab_at_fraction(double fraction);

    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dvexo::core
