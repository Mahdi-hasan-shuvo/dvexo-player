#pragma once
// dupes::IFrameSource backed by core::FrameGrabber (libmpv software render).
// Every open/grab is bounded by GrabOptions::timeout_ms. Structured exceptions
// raised on the calling thread are caught; the grabber is then abandoned (not
// destroyed: its state is unknown) and a fresh one is used for the next file.
// A crash on one of libmpv's own threads still ends worker.exe; the client sees
// the disconnect, and the cache's "Attempting" marker makes the next scan skip
// that file (see dupes/media_cache.h).
#include "core/frame_grabber.h"
#include "dupes/frame_source.h"

#include <filesystem>
#include <memory>

namespace dvexo::worker {

class MpvFrameSource final : public dupes::IFrameSource {
public:
    MpvFrameSource(core::GrabOptions options, bool exact_seek);
    ~MpvFrameSource() override;

    Result<dupes::MediaInfo> probe(const std::filesystem::path& file) override;
    Result<dupes::BgraImage> frame_at_fraction(const std::filesystem::path& file, double fraction) override;

private:
    Result<core::MediaProbe> ensure_open(const std::filesystem::path& file);
    void abandon();
    Result<dupes::MediaInfo> open_still(const std::filesystem::path& file);

    core::GrabOptions options_;
    bool exact_seek_;
    std::unique_ptr<core::FrameGrabber> grabber_;
    std::filesystem::path current_;
    bool open_ok_ = false;
    std::string open_error_;
    core::MediaProbe probe_;
    std::filesystem::path still_path_;  // last picture decoded by Windows
    dupes::BgraImage still_;
};

// Runs fn(ctx) and returns 0, or the SEH exception code if one was raised on this thread.
unsigned long seh_guard(void (*fn)(void*), void* ctx);

template <typename F> unsigned long seh_invoke(F& f) {
    return seh_guard([](void* p) { (*static_cast<F*>(p))(); }, &f);
}

} // namespace dvexo::worker
