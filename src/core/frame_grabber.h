#pragma once
// FrameGrabber: decode single frames from a media file into BGRA memory using
// libmpv's software render API (no window, no GPU). Used by worker.exe (duplicate
// finder, seek previews) and thumbhost.dll (Explorer thumbnails).
//
// Not thread-safe per instance; create one per thread. Every call is bounded by
// GrabOptions::timeout_ms; a hung decode returns an error instead of blocking.
// Destruction calls mpv_terminate_destroy(), which joins mpv's threads: callers
// that cannot tolerate a stuck decoder thread (Explorer's surrogate) must run the
// grabber on a thread they are prepared to abandon (see shellext/).
#include "common/result.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace dvexo::core {

struct Frame {
    int width = 0;             // pixels
    int height = 0;            // pixels
    int stride = 0;            // bytes per row (width * 4)
    std::vector<uint8_t> bgra; // premultiplied BGRA, top-down, alpha = 255 (opaque)
};

struct MediaProbe {
    double duration_s = 0.0; // 0 if unknown (e.g. still image)
    int width = 0;           // display size (aspect-corrected) when known
    int height = 0;
    double fps = 0.0;
    int64_t bitrate = 0;    // bits/s, 0 if unknown
    bool has_video = false; // real video or a still image; cover art does not count
    bool has_audio = false;
};

struct GrabOptions {
    int max_edge = 256;    // longest side of the output frame; aspect preserved, never upscaled
    int timeout_ms = 4000; // per open() / grab() call
    bool hwdec = false;    // software decode is safer in helper processes
};

// Random-access byte source for media that is not a plain file path (e.g. a shell
// IStream). FrameGrabber serialises all calls with its own mutex, but they arrive on
// libmpv's demuxer thread, not the thread that called open_source().
class ByteSource {
public:
    virtual ~ByteSource() = default;
    // Read up to n bytes at absolute offset. Bytes read, 0 at EOF, -1 on error.
    virtual int64_t read_at(uint64_t offset, void* buf, uint64_t n) = 0;
    // Total size in bytes, or -1 if unknown.
    virtual int64_t size() = 0;
};

class FrameGrabber {
public:
    explicit FrameGrabber(GrabOptions options = {});
    ~FrameGrabber();
    FrameGrabber(const FrameGrabber&) = delete;
    FrameGrabber& operator=(const FrameGrabber&) = delete;

    // Opens the file and reads basic stream info. Fails fast on corrupt/zero-byte files.
    // Long (> MAX_PATH) and Unicode paths are supported.
    Result<MediaProbe> open(const std::filesystem::path& file);

    // Same as open(), reading through `source`. `name_hint` (e.g. "clip.mp4") only
    // helps format probing; it is never opened.
    Result<MediaProbe> open_source(std::shared_ptr<ByteSource> source, const std::string& name_hint = {});

    // Frame at an absolute time (seconds) of the opened file. Default is a keyframe
    // ("fast") seek: the nearest keyframe, cheap. exact = true decodes up to the exact
    // time (slower; cost grows with the keyframe interval).
    Result<Frame> grab_at(double seconds, bool exact = false);

    // Frame at a fraction of the duration (0..1). Uses `seconds` 0 when duration unknown.
    Result<Frame> grab_at_fraction(double fraction, bool exact = false);

    // Representative frame for a thumbnail: tries `fraction`, and if that frame is
    // near-black (see is_mostly_black) tries 0.30 and 0.50 with exact seeks, returning the first good
    // frame (or the brightest one if all are dark). Still images return their only frame.
    Result<Frame> grab_representative(double fraction = 0.10);

    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// True when at least `ratio` of sampled pixels have luma below `luma_threshold` (0..255).
bool is_mostly_black(const Frame& frame, int luma_threshold = 24, double ratio = 0.95);

// Mean luma (0..255) over a sparse sample of the frame; 0 for an empty frame.
double mean_luma(const Frame& frame);

} // namespace dvexo::core
