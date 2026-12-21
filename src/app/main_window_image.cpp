// Image viewer: pictures open in our own Direct2D view (WIC decode off the UI thread) instead of
// going through the video engine. First paint uses a screen-sized decode; full resolution is loaded
// only when the user zooms in far enough to need it. Animated GIFs play frame by frame.
// If Windows has no codec for a file, mpv gets a try before an error is shown.
#include "app/main_window.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/strings.h"
#include "imageview/image_metadata.h"
#include "imageview/wic_decoder.h"
#include "platform/file_types.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <format>
#include <utility>

namespace dvexo::app {
namespace {

constexpr UINT WM_APP_VIEWER_IMAGE = WM_APP + 10;
constexpr UINT_PTR kTimerAnim = 7;
constexpr int kFirstPaintEdge = 2560;  // sharp when fitted on a 1440p screen, quick to decode
constexpr int kMaxEdge = 16384;        // full resolution; the largest bitmap Direct2D allows

// Formats every Windows can decode: a failure means the file is damaged. Others (HEIC, AVIF, WebP, RAW)
// can be listed by WIC while the codec inside is missing, so mpv gets a try first.
constexpr std::wstring_view kBuiltInFormats[] = {L".jpg", L".jpeg", L".jpe", L".jfif", L".png", L".gif", L".bmp",
                                                 L".dib", L".tif", L".tiff", L".ico"};

struct ViewerImage {
    uint64_t gen = 0;
    bool full = false;
    std::filesystem::path path;
    imageview::DecodedImage img;
    std::string error;
};

}  // namespace

bool MainWindow::is_image_file(const std::filesystem::path& p) {
    return platform::family_of(p.wstring()) == platform::MediaFamily::Image;
}

bool MainWindow::is_av_file(const std::filesystem::path& p) {
    const auto f = platform::family_of(p.wstring());
    return f && *f != platform::MediaFamily::Image;
}

void MainWindow::open_image(const std::filesystem::path& file) {
    if (player_.valid()) {  // also while a video is still opening, or it would play behind the picture
        save_resume();
        player_.stop();
    }
    image_mode_ = true;
    image_path_ = file;
    image_w_ = image_h_ = 0;
    image_full_requested_ = false;
    KillTimer(hwnd_, kTimerAnim);
    anim_.reset();
    const uint64_t gen = ++image_gen_;
    if (!tasks_) tasks_ = std::make_unique<TaskQueue>();
    request_image_pixels(gen, false);  // decodes while the graphics are still starting
    if (!gfx_) {
        if (gfx_deferred_) {
            gfx_deferred_ = false;
            init_graphics();
        }
        return;  // on_graphics_ready continues with show_image_view()
    }
    show_image_view();
}

void MainWindow::show_image_view() {
    if (!image_view_) {
        image_view_ = std::make_unique<ui::ImageView>(*gfx_);
        RECT rc;
        GetClientRect(hwnd_, &rc);
        image_view_->resize(dip(rc.right), dip(rc.bottom));
    }
    image_view_->set_visible(true);
    push_model();
    update_timers();
    if (pending_viewer_image_) on_viewer_image(std::exchange(pending_viewer_image_, 0));
}

void MainWindow::request_image_pixels(uint64_t gen, bool full) {
    // Full resolution can take a while: decode it on the bulk queue so the next picture never waits.
    auto& queue = full ? thumbs_ : tasks_;
    queue->post([this_gen = &image_gen_, gen, full, path = image_path_, hwnd = hwnd_] {
        const int64_t t0 = now_ms();
        if (*this_gen != gen) return;  // the user already moved on
        auto r = std::make_unique<ViewerImage>();
        r->gen = gen;
        r->full = full;
        r->path = path;
        auto d = imageview::decode(path, full ? kMaxEdge : kFirstPaintEdge);
        if (d) r->img = std::move(*d);
        else r->error = d.error();
        log::info("image {} decode: {} ms", full ? "full" : "first", now_ms() - t0);
        if (PostMessageW(hwnd, WM_APP_VIEWER_IMAGE, 0, reinterpret_cast<LPARAM>(r.get()))) r.release();
    });
}

void MainWindow::on_viewer_image(LPARAM lp) {
    if (image_mode_ && !gfx_) {
        std::unique_ptr<ViewerImage> older(reinterpret_cast<ViewerImage*>(std::exchange(pending_viewer_image_, lp)));
        return;
    }
    std::unique_ptr<ViewerImage> r(reinterpret_cast<ViewerImage*>(lp));
    if (!image_mode_ || r->gen != image_gen_ || !image_view_) return;
    if (!r->error.empty()) {
        if (r->full) return;  // keep the reduced-size picture
        log::warn("image decode failed: {}", r->error);
        const std::wstring ext = fold_case(r->path.extension().wstring());
        if (std::ranges::find(kBuiltInFormats, ext) != std::end(kBuiltInFormats)) {
            image_view_->set_message(L"This picture can't be shown", L"The file is damaged or incomplete.");
            push_model();
            return;
        }
        if (!engine_started_) start_engine();
        if (!player_.valid()) {
            show_image_error(r->path);
            return;
        }
        leave_image_mode();
        image_fallback_ = true;  // if mpv fails too, on_playback_ended comes back with show_image_error()
        player_.load(r->path);
        push_model();
        return;
    }
    const auto& i = r->img;
    if (r->full) {
        image_view_->replace_pixels(i.bgra.data(), i.width, i.height, i.stride());
        return;
    }
    image_w_ = i.info.width;
    image_h_ = i.info.height;
    if (!image_view_->set_image(i.bgra.data(), i.width, i.height, i.stride(), image_w_, image_h_))
        osd(L"Can't show this image", L"The graphics device rejected it");
    if (i.info.animated) {
        anim_ = std::make_unique<imageview::AnimationDecoder>();
        if (anim_->open(r->path, kFirstPaintEdge)) SetTimer(hwnd_, kTimerAnim, 20, nullptr);
        else anim_.reset();
    }
    if (t_first_frame_ == 0) {
        t_first_frame_ = ms_since_start();
        log::info("first image at {:.1f} ms", t_first_frame_);
        if (!launch_.perf_report.empty()) SetTimer(hwnd_, 5 /*kTimerPerfExit*/, 1500, nullptr);
    }
    push_model();
}

// Neither Windows nor mpv could open it. Stay on this picture so Previous and Next still work.
void MainWindow::show_image_error(const std::filesystem::path& file) {
    image_fallback_ = false;
    image_mode_ = true;
    image_path_ = file;
    image_w_ = image_h_ = 0;
    show_image_view();
    image_view_->set_message(L"This picture can't be shown",
                             L"The file is damaged, or Windows has no codec for this format.");
    push_model();
}

void MainWindow::on_image_animation_tick() {
    KillTimer(hwnd_, kTimerAnim);
    if (!image_mode_ || !anim_ || !image_view_) return;
    auto f = anim_->next();
    if (!f) return;
    if (!IsIconic(hwnd_)) image_view_->replace_pixels(f->bgra, f->width, f->height, f->width * 4);
    SetTimer(hwnd_, kTimerAnim, static_cast<UINT>(std::clamp(f->delay_ms, 20, 10000)), nullptr);
}

void MainWindow::leave_image_mode() {
    if (!image_mode_) return;
    image_mode_ = false;
    image_drag_ = false;
    ++image_gen_;
    KillTimer(hwnd_, kTimerAnim);
    anim_.reset();
    if (image_view_) {
        image_view_->clear();
        image_view_->set_visible(false);
    }
}

void MainWindow::after_image_view_change() {
    // image_w_ is 0 until the first decode of the current picture is on screen.
    if (image_view_ && image_w_ > 0 && image_view_->wants_more_pixels() && !image_full_requested_ && !anim_) {
        image_full_requested_ = true;
        request_image_pixels(image_gen_, true);
    }
    push_model();
}

void MainWindow::step_image(int dir) {
    if (auto n = dir > 0 ? playlist_.next(true) : playlist_.previous()) {
        play_index(*n);
    } else if (playlist_.size() > 1) {  // wrap around, like Photos does
        play_index(dir > 0 ? 0 : playlist_.size() - 1);
    }
}

// Actions that mean something else (or nothing) for a picture. Returns false to run the normal one.
bool MainWindow::execute_image_action(core::Action a) {
    using A = core::Action;
    if (image_fallback_ && !on_page()) {  // a picture shown by mpv: arrows still change picture
        if (a == A::SeekForward || a == A::SeekForwardLarge) return step_image(1), true;
        if (a == A::SeekBack || a == A::SeekBackLarge) return step_image(-1), true;
    }
    if (!image_mode_ || on_page()) return false;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const float cx = dip(rc.right) / 2, cy = dip(rc.bottom) / 2;
    switch (a) {
    case A::SeekForward:
    case A::SeekForwardLarge:
    case A::Next:
    case A::PlayPause: step_image(1); return true;
    case A::SeekBack:
    case A::SeekBackLarge:
    case A::Previous: step_image(-1); return true;
    case A::VolumeUp:
    case A::VolumeDown:
        if (image_view_) image_view_->zoom_step(a == A::VolumeUp ? 1 : -1, cx, cy);
        after_image_view_change();
        return true;
    case A::Stop:
        leave_image_mode();
        push_model();
        return true;
    case A::MediaInfo: show_image_info(); return true;
    case A::CaptureText:
        switch_section(ui::Section::Ocr);
        ocr_page_load(image_path_);
        return true;
    // Playback-only actions do nothing on a picture.
    case A::FrameNext: case A::FramePrev: case A::SpeedUp: case A::SpeedDown: case A::SpeedReset: case A::Mute:
    case A::CycleAudio: case A::CycleSubtitle: case A::SubDelayPlus: case A::SubDelayMinus: case A::AbLoop:
    case A::ChapterNext: case A::ChapterPrev: case A::Screenshot: case A::ScreenshotNoSubs: case A::CopySubtitle:
    case A::MarkIn: case A::MarkOut: case A::ExportClip: case A::AddBookmark: return true;
    default: return false;
    }
}

// Keys only the viewer has. (+/-/0/1/R; arrows and Space arrive through execute_image_action.)
bool MainWindow::on_image_key(WPARAM vk, bool ctrl) {
    if (!image_mode_ || on_page() || !image_view_ || ctrl) return false;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const float cx = dip(rc.right) / 2, cy = dip(rc.bottom) / 2;
    switch (vk) {
    case VK_OEM_PLUS:
    case VK_ADD: image_view_->zoom_step(1, cx, cy); break;
    case VK_OEM_MINUS:
    case VK_SUBTRACT: image_view_->zoom_step(-1, cx, cy); break;
    case '0':
    case VK_NUMPAD0: image_view_->set_mode(imageview::FitMode::Fit); break;
    case '1':
    case VK_NUMPAD1: image_view_->set_mode(imageview::FitMode::Actual); break;
    case 'R': image_view_->rotate(GetKeyState(VK_SHIFT) & 0x8000 ? -1 : 1); break;
    case VK_HOME: if (!playlist_.empty()) play_index(0); return true;
    case VK_END: if (!playlist_.empty()) play_index(playlist_.size() - 1); return true;
    default: return false;
    }
    after_image_view_change();
    return true;
}

bool MainWindow::on_image_mouse(UINT msg, float x, float y) {
    if (!image_mode_ || !image_view_) return false;
    switch (msg) {
    case WM_LBUTTONDOWN:
        if (overlay_->hit_chrome(x, y) || overlay_->menu_open()) return false;
        image_drag_ = true;
        drag_x_ = x;
        drag_y_ = y;
        SetCapture(hwnd_);
        return true;
    case WM_MOUSEMOVE:
        if (!image_drag_) return false;
        image_view_->pan_by(x - drag_x_, y - drag_y_);
        drag_x_ = x;
        drag_y_ = y;
        return true;
    case WM_LBUTTONUP:
        if (!image_drag_) return false;
        image_drag_ = false;
        ReleaseCapture();
        return true;
    case WM_LBUTTONDBLCLK:
        if (overlay_->hit_chrome(x, y)) return false;
        image_view_->toggle_fit(x, y);
        after_image_view_change();
        return true;
    default: return false;
    }
}

void MainWindow::fill_image_model(ui::ViewModel& vm) const {
    vm.has_media = true;
    vm.is_image = true;
    vm.title = image_path_.filename().wstring();
    vm.fullscreen = fullscreen_;
    vm.always_on_top = settings_.always_on_top;
    vm.has_playlist = playlist_.size() > 1;
    if (playlist_.size() > 1)
        vm.image_info = std::format(L"{} / {}", playlist_.current_index().value_or(0) + 1, playlist_.size());
    if (image_w_ > 0) {
        vm.image_info += std::format(L"{}{}\u00D7{}", vm.image_info.empty() ? L"" : L"  \u00B7  ", image_w_, image_h_);
        if (image_view_) vm.image_info += std::format(L"  \u00B7  {:.0f}%", image_view_->scale() * 100.0);
    }
    vm.image_fit = !image_view_ || image_view_->mode() == imageview::FitMode::Fit;
}

void MainWindow::show_image_info() {
    if (!overlay_) return;
    auto md = imageview::read_metadata(image_path_);
    if (!md) {
        osd(L"No details available", image_path_.filename().wstring());
        return;
    }
    ui::Menu m;
    m.id = 0;  // informational
    m.title = L"IMAGE INFO";
    m.width = 340;
    m.detail_w = 200;
    auto row = [&m](std::wstring label, std::wstring value) {
        if (!value.empty()) m.items.push_back({std::move(label), std::move(value), false, true, false, 0, true});
    };
    row(L"Size", std::format(L"{}\u00D7{} \u00B7 {:.1f} MP", md->info.width, md->info.height,
                             md->info.width * static_cast<double>(md->info.height) / 1e6));
    row(L"File", std::format(L"{:.2f} MB", static_cast<double>(md->file_size) / 1e6));
    std::wstring format = md->info.container;  // "JPEG Decoder"
    if (const auto at = format.rfind(L" Decoder"); at != std::wstring::npos) format.resize(at);
    row(L"Format", format);
    if (md->info.animated) row(L"Frames", std::to_wstring(md->info.frame_count));
    std::wstring camera = md->camera_make;
    if (!md->camera_model.empty())
        camera = md->camera_model.starts_with(camera) ? md->camera_model : camera + L" " + md->camera_model;
    row(L"Camera", camera);
    row(L"Taken", md->date_taken);
    row(L"Exposure", md->exposure_text());
    if (md->f_number) row(L"Aperture", std::format(L"f/{:.1f}", *md->f_number));
    if (md->iso) row(L"ISO", std::to_wstring(*md->iso));
    if (md->focal_length_mm) row(L"Focal length", std::format(L"{:.0f} mm", *md->focal_length_mm));
    row(L"Color", md->color_profile);
    if (md->has_gps) row(L"Location", L"Contains GPS data");
    RECT rc;
    GetClientRect(hwnd_, &rc);
    overlay_->open_menu(m, {dip(rc.right) - 190, dip(rc.bottom) - 64, 1, 1});
}

}  // namespace dvexo::app
