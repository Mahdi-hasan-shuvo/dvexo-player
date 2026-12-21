// Seek-bar previews: a small frame above the seek bar while the pointer is on it. Frames come from
// worker.exe (disk-cached there); a few recent ones stay in memory. One request is in flight at a
// time and only the newest hover position waits, so fast scrubbing never builds a backlog.
#include "app/main_window.h"

#include "common/strings.h"
#include "imageview/wic_decoder.h"

#include <algorithm>
#include <cmath>

namespace dvexo::app {
namespace {

constexpr UINT WM_APP_PREVIEW_IMAGE = WM_APP + 11;
constexpr int kPreviewEdge = 320;
constexpr int64_t kNothingShown = -100;
constexpr size_t kKeepInMemory = 24;  // 320x180 BGRA = 225 KB each

struct PreviewImage {
    uint64_t gen;
    int64_t slot;
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;
};

}  // namespace

void MainWindow::preview_hover(double seconds) {
    const auto& s = player_.state();
    if (!settings_.seek_previews || !s.loaded || !s.has_video || s.is_image || s.duration <= 1 || !tasks_) return;
    if (preview_path_ != s.path) preview_reset();
    preview_path_ = s.path;
    preview_step_ = std::clamp(s.duration / 200.0, 0.5, 10.0);
    const auto slot = static_cast<int64_t>(std::lround(seconds / preview_step_));
    if (slot == preview_slot_) return;
    preview_slot_ = slot;
    for (auto it = preview_cache_.begin(); it != preview_cache_.end(); ++it)
        if (it->slot == slot) {
            overlay_->set_preview_image(it->bgra.data(), it->w, it->h, it->w * 4);
            preview_shown_slot_ = slot;
            preview_cache_.splice(preview_cache_.begin(), preview_cache_, it);
            return;
        }
    // Keep a close frame until the right one arrives; clear one from somewhere else in the film.
    if (std::abs(slot - preview_shown_slot_) > 3) {
        overlay_->set_preview_image(nullptr, 0, 0, 0);
        preview_shown_slot_ = kNothingShown;
    }
    preview_pump();
}

void MainWindow::preview_end() { preview_slot_ = -1; }

void MainWindow::preview_reset() {
    ++preview_gen_;
    preview_cache_.clear();
    preview_slot_ = -1;
    preview_path_.clear();
    preview_shown_slot_ = kNothingShown;
    if (overlay_) overlay_->set_preview_image(nullptr, 0, 0, 0);
}

void MainWindow::preview_pump() {
    if (preview_busy_ || preview_slot_ < 0) return;
    for (const auto& p : preview_cache_)
        if (p.slot == preview_slot_) return;
    preview_busy_ = true;
    preview_sent_slot_ = preview_slot_;
    preview_sent_gen_ = preview_gen_;
    const double t = std::min(static_cast<double>(preview_slot_) * preview_step_, player_.state().duration - 0.5);
    worker_send_kind("thumbs.seek_preview",
                     {{"path", narrow(preview_path_.wstring())},
                      {"time", std::max(0.0, t)},
                      {"max_edge", kPreviewEdge},
                      {"cache_mb", settings_.preview_cache_mb}},
                     kSeekPreviewKind, preview_slot_);
}

// Worker answered (or failed: empty file).
void MainWindow::on_preview_file(const std::filesystem::path& file) {
    if (file.empty()) {  // skip this position; a later hover position may still work
        preview_busy_ = false;
        if (preview_slot_ != preview_sent_slot_) preview_pump();
        return;
    }
    tasks_->post([file, gen = preview_sent_gen_, slot = preview_sent_slot_, hwnd = hwnd_] {
        auto r = std::make_unique<PreviewImage>(PreviewImage{gen, slot});
        if (auto img = imageview::decode(file, kPreviewEdge)) {
            r->w = img->width;
            r->h = img->height;
            r->bgra = std::move(img->bgra);
            for (size_t i = 3; i < r->bgra.size(); i += 4) r->bgra[i] = 255;  // video frames are opaque
        }
        if (PostMessageW(hwnd, WM_APP_PREVIEW_IMAGE, 0, reinterpret_cast<LPARAM>(r.get()))) r.release();
    });
}

void MainWindow::on_preview_image(LPARAM lp) {
    std::unique_ptr<PreviewImage> r(reinterpret_cast<PreviewImage*>(lp));
    preview_busy_ = false;
    if (r->gen == preview_gen_ && r->w > 0) {
        // The pointer may have moved on. Show a close frame while waiting, never one from elsewhere,
        // and never over the exact frame.
        const bool exact = r->slot == preview_slot_;
        if (overlay_ && (exact || (preview_shown_slot_ != preview_slot_ && std::abs(r->slot - preview_slot_) <= 3))) {
            overlay_->set_preview_image(r->bgra.data(), r->w, r->h, r->w * 4);
            preview_shown_slot_ = r->slot;
        }
        preview_cache_.push_front({r->slot, r->w, r->h, std::move(r->bgra)});
        if (preview_cache_.size() > kKeepInMemory) preview_cache_.pop_back();
    }
    if (preview_slot_ != r->slot || r->gen != preview_gen_) preview_pump();
}

}  // namespace dvexo::app
