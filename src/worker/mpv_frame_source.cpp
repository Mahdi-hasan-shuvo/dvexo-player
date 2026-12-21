#include "worker/mpv_frame_source.h"

#include "common/log.h"
#include "common/strings.h"
#include "dupes/media_kind.h"
#include "imageview/wic_decoder.h"

#include <format>
#include <optional>

#include <objbase.h>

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

// About ten times faster than mpv for a photo. mpv stays the fallback for formats Windows lacks.
Result<dupes::MediaInfo> MpvFrameSource::open_still(const std::filesystem::path& file) {
    struct Com {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~Com() {
            if (SUCCEEDED(hr)) CoUninitialize();
        }
    };
    static thread_local Com com;
    still_path_.clear();
    std::optional<Result<imageview::DecodedImage>> r;
    auto call = [&] { r.emplace(imageview::decode(file, options_.max_edge)); };
    if (unsigned long code = seh_invoke(call)) {
        log::error("picture codec: exception 0x{:08X} decoding {}", code, narrow(file.wstring()));
        return Error{"picture codec crashed"};
    }
    if (!r->ok()) return Error{r->error()};
    auto& img = r->value();
    still_ = {img.width, img.height, img.stride(), std::move(img.bgra)};
    still_path_ = file;
    return dupes::MediaInfo{0.0, img.info.width, img.info.height, 0};
}

Result<dupes::MediaInfo> MpvFrameSource::probe(const std::filesystem::path& file) {
    if (dupes::kind_of_path(file.wstring()) == dupes::MediaKind::Image)
        if (auto s = open_still(file)) return s;
    // Audio files have no video: probe them without insisting on a picture.
    auto r = ensure_open(file);
    if (!r && open_error_ == "no video stream")
        return dupes::MediaInfo{probe_.duration_s, 0, 0, probe_.bitrate};
    if (!r) return Error{r.error()};
    return dupes::MediaInfo{r->duration_s, r->width, r->height, r->bitrate};
}

Result<dupes::BgraImage> MpvFrameSource::frame_at_fraction(const std::filesystem::path& file,
                                                           double fraction) {
    if (file == still_path_) return still_;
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
