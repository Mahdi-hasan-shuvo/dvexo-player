// Text capture: grab the current frame at full resolution, let the user drag a region (or
// press Enter for the whole frame), run OCR on a helper thread, show the text with Copy actions.
// The OCR engine is created per call and released afterwards (nothing stays loaded).
#include "app/main_window.h"

#include "common/log.h"
#include "common/strings.h"
#include "ocr/ocr_service.h"

#include <algorithm>
#include <cmath>

namespace dvexo::app {
namespace {

constexpr UINT WM_APP_OCR_DONE = WM_APP + 4;
constexpr int kMenuOcr = 90;

struct OcrOutcome {
    bool for_page = false;
    std::wstring language;
    std::vector<std::wstring> lines;
    std::vector<ui::RectF> boxes;
    std::wstring error;
};

} // namespace

ui::RectF MainWindow::video_rect() const {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const float w = dip(rc.right), h = dip(rc.bottom);
    const double a = player_.state().video_aspect;
    if (a <= 0 || w <= 0 || h <= 0) return {0, 0, w, h};
    if (w / h > a) {
        const float vw = static_cast<float>(h * a);
        return {(w - vw) / 2, 0, vw, h};
    }
    const float vh = static_cast<float>(w / a);
    return {0, (h - vh) / 2, w, vh};
}

void MainWindow::start_text_capture() {
    const auto& s = player_.state();
    if (!s.loaded || !(s.has_video || s.is_image) || !overlay_) {
        osd(L"Nothing to read", L"Text capture works on video and images");
        return;
    }
    if (ocr_thread_.joinable()) return;  // one capture at a time
    capture_resume_ = !s.paused;
    if (capture_resume_) player_.set_pause(true);
    capture_frame_ = player_.screenshot_raw(true);  // with subtitles: their text is often what's wanted
    if (!capture_frame_) {
        osd(L"Couldn't grab the frame", L"Text capture");
        if (capture_resume_) player_.set_pause(false);
        return;
    }
    overlay_->begin_region_select(video_rect(),
                                  L"Drag over the text \u00B7 Enter for the whole frame \u00B7 Esc to cancel");
}

void MainWindow::on_region_selected(const ui::RectF& r) {
    if (!capture_frame_) return;
    capture_resume_ = false;  // a result is coming: stay paused
    const ui::RectF v = video_rect();
    const auto& f = *capture_frame_;
    // Map the DIP selection inside the video rectangle to frame pixels.
    const double sx = f.width / static_cast<double>(v.w), sy = f.height / static_cast<double>(v.h);
    ocr::RectI region{static_cast<int>(std::floor((r.x - v.x) * sx)), static_cast<int>(std::floor((r.y - v.y) * sy)),
                      static_cast<int>(std::ceil(r.w * sx)), static_cast<int>(std::ceil(r.h * sy))};
    region.x = std::clamp(region.x, 0, f.width - 1);
    region.y = std::clamp(region.y, 0, f.height - 1);
    region.w = std::clamp(region.w, 1, f.width - region.x);
    region.h = std::clamp(region.h, 1, f.height - region.y);
    const bool whole = region.w >= f.width - 2 && region.h >= f.height - 2;

    osd(L"Reading\u2026", L"Text capture");
    auto frame = std::make_shared<core::RawFrame>(std::move(*capture_frame_));
    capture_frame_.reset();
    launch_ocr(frame, whole ? std::nullopt : std::optional<ocr::RectI>(region), false);
}

bool MainWindow::launch_ocr(std::shared_ptr<const core::RawFrame> frame, std::optional<ocr::RectI> region,
                            bool for_page) {
    if (ocr_thread_.joinable() || !frame) return false;
    ocr_thread_ = std::thread([frame, region, for_page, hwnd = hwnd_] {
        auto* out = new OcrOutcome;
        out->for_page = for_page;
        try {
        ocr::OcrService svc;
        ocr::OcrRequest req;
        req.region = region;
        req.languages = {L"bn", L"en"};  // Bangla first when installed
        req.fallback_to_profile = true; // otherwise whatever Windows has
        ocr::BgraImage img{frame->width, frame->height, frame->stride,
                           std::span<const uint8_t>(frame->bgra.data(), frame->bgra.size())};
        ocr::OcrFailure failure;
        auto res = svc.recognize(img, req, &failure);
        if (res) {
            out->language = res->language;
            for (const auto& l : res->lines) {
                out->lines.push_back(l.text);
                out->boxes.push_back({l.box.x, l.box.y, l.box.w, l.box.h});
            }
            if (out->lines.empty()) out->error = region ? L"No text found in the selection." : L"No text found.";
        } else {
            out->error = failure.install_steps.empty() ? widen(res.error()) : failure.install_steps;
        }
        } catch (const std::exception& e) {
            out->error = L"Text capture failed: " + widen(e.what());
        }
        if (!PostMessageW(hwnd, WM_APP_OCR_DONE, 0, reinterpret_cast<LPARAM>(out))) delete out;
    });
    return true;
}

void MainWindow::on_ocr_done(LPARAM lp) {
    if (ocr_thread_.joinable()) ocr_thread_.join();
    std::unique_ptr<OcrOutcome> o(reinterpret_cast<OcrOutcome*>(lp));
    if (o->for_page) on_page_ocr_done(o->language, o->lines, o->boxes, o->error);
    else show_ocr_result(o->language, o->lines, o->error);
}

void MainWindow::show_ocr_result(const std::wstring& language, const std::vector<std::wstring>& lines,
                                 const std::wstring& error) {
    if (!overlay_) return;
    ocr_lines_ = lines;
    ui::Menu m;
    m.id = kMenuOcr;
    m.width = 440;
    m.title = language.empty() ? L"RECOGNIZED TEXT" : L"RECOGNIZED TEXT \u00B7 " + language;
    if (!error.empty()) {
        // Error / missing-language steps: one row per line of the message.
        size_t start = 0;
        while (start <= error.size() && m.items.size() < 8) {
            size_t nl = error.find(L'\n', start);
            std::wstring row = error.substr(start, nl == std::wstring::npos ? std::wstring::npos : nl - start);
            if (!row.empty() && row.back() == L'\r') row.pop_back();
            if (!row.empty()) m.items.push_back({row, L"", false, true, false, 0, true});
            if (nl == std::wstring::npos) break;
            start = nl + 1;
        }
    } else {
        for (size_t i = 0; i < lines.size() && i < 10; ++i) m.items.push_back({lines[i], L"", false, true, false, 0, true});
        if (lines.size() > 10)
            m.items.push_back({std::to_wstring(lines.size() - 10) + L" more lines (included in Copy)", L"", false, false});
        m.items.push_back({L"Copy text", L"", false, true, true, 1});
        m.items.push_back({L"Copy as one line", L"", false, true, false, 2});
    }
    const ui::RectF v = video_rect();
    overlay_->open_menu(m, {v.x + v.w / 2, v.bottom() - 72, 1, 1});
}

} // namespace dvexo::app
