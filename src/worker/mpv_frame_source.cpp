#include "worker/mpv_frame_source.h"

#include "common/log.h"
#include "common/strings.h"

#include <format>
#include <optional>

namespace dvexo::worker {

MpvFrameSource::MpvFrameSource(core::GrabOptions options, bool exact_seek)
    : options_(options), exact_seek_(exact_seek) {}

MpvFrameSource::~MpvFrameSource() = default;

void MpvFrameSource::abandon() {
    // Deliberately leaked: destroying a grabber whose call crashed could hang or crash again.
    (void)grabber_.release();
    current_.clear();
    open_ok_ = false;
}

Result<core::MediaProbe> MpvFrameSource::ensure_open(const std::filesystem::path& file) {
    if (file == current_) {
        if (open_ok_) return probe_;
        return Error{open_error_};
    }
    if (!grabber_) grabber_ = std::make_unique<core::FrameGrabber>(options_);
    current_ = file;
    std::optional<Result<core::MediaProbe>> r;
    auto call = [&] { r.emplace(grabber_->open(file)); };
    if (unsigned long code = seh_invoke(call)) {
        log::error("frame source: exception 0x{:08X} opening {}", code, narrow(file.wstring()));
        abandon();
        return Error{std::format("decoder crashed (0x{:08X})", code)};
    }
    open_ok_ = r->ok();
    if (open_ok_)
        probe_ = r->value();
    else
        open_error_ = r->error();
    if (open_ok_ && !probe_.has_video) {
        open_ok_ = false;
        open_error_ = "no video stream";
    }
    if (!open_ok_) return Error{open_error_};
    return probe_;
}

Result<dupes::MediaInfo> MpvFrameSource::probe(const std::filesystem::path& file) {
    // Audio files have no video: probe them without insisting on a picture.
    auto r = ensure_open(file);
    if (!r && open_error_ == "no video stream")
        return dupes::MediaInfo{probe_.duration_s, 0, 0, probe_.bitrate};
    if (!r) return Error{r.error()};
    return dupes::MediaInfo{r->duration_s, r->width, r->height, r->bitrate};
}

Result<dupes::BgraImage> MpvFrameSource::frame_at_fraction(const std::filesystem::path& file,
                                                           double fraction) {
    if (auto r = ensure_open(file); !r) return Error{r.error()};
    std::optional<Result<core::Frame>> f;
    auto call = [&] { f.emplace(grabber_->grab_at_fraction(fraction, exact_seek_)); };
    if (unsigned long code = seh_invoke(call)) {
        log::error("frame source: exception 0x{:08X} decoding {}", code, narrow(file.wstring()));
        abandon();
        return Error{std::format("decoder crashed (0x{:08X})", code)};
    }
    if (!f->ok()) {
        // A timed-out grabber is reset by FrameGrabber itself; reopen on the next call.
        current_.clear();
        return Error{f->error()};
    }
    core::Frame& fr = f->value();
    dupes::BgraImage img;
    img.width = fr.width;
    img.height = fr.height;
    img.stride = fr.stride;
    img.pixels = std::move(fr.bgra);
    return img;
}

} // namespace dvexo::worker
