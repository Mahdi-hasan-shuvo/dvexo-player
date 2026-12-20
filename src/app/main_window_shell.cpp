// Windows shell integration: System Media Transport Controls (media keys, lock-screen /
// volume flyout), taskbar progress and thumbnail toolbar, crash note.
#include "app/main_window.h"

#include "common/strings.h"

namespace dvexo::app {

void MainWindow::init_shell_integration() {
    smtc_ = std::make_unique<platform::MediaControls>(hwnd_, platform::MediaCallbacks{
        [this](platform::MediaButton b) { on_media_button(b); },
        [this](double s) { player_.seek_absolute(s, false); },
    });
    taskbar_ = std::make_unique<platform::Taskbar>(hwnd_);
    platform::Taskbar::allow_messages(hwnd_);
    const int px = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(hwnd_));
    thumb_icons_ = {platform::make_glyph_icon(platform::Glyph::Previous, px),
                    platform::make_glyph_icon(platform::Glyph::Play, px),
                    platform::make_glyph_icon(platform::Glyph::Pause, px),
                    platform::make_glyph_icon(platform::Glyph::Next, px)};
    taskbar_->set_icons(thumb_icons_);
    if (player_.state().loaded) update_shell_integration(core::kChangedFile | core::kChangedPause);
}

void MainWindow::update_shell_integration(uint32_t ch) {
    if (!smtc_ || !taskbar_) return;
    const auto& s = player_.state();
    if (ch & core::kChangedFile) {
        if (s.loaded) {
            platform::MediaMetadata meta;
            meta.kind = s.is_image ? platform::MediaKind::Image
                        : s.has_video ? platform::MediaKind::Video
                                      : platform::MediaKind::Music;
            meta.title = widen(s.title);
            smtc_->set_metadata(meta);
        }
        const bool nav = playlist_.size() > 1;
        smtc_->set_navigation(nav, nav);
        taskbar_->set_navigation(nav, nav);
    }
    if (ch & (core::kChangedPause | core::kChangedFile)) {
        const auto st = !s.loaded ? platform::PlaybackState::Stopped
                        : s.paused ? platform::PlaybackState::Paused
                                   : platform::PlaybackState::Playing;
        // SMTC is created on first use: don't spin it up before any media has played.
        if (s.loaded || smtc_->available()) smtc_->set_playback(st);
        taskbar_->set_playing(s.loaded && !s.paused);
    }
    if ((ch & (core::kChangedSeek | core::kChangedPause | core::kChangedFile)) && s.loaded && s.duration > 0)
        smtc_->set_timeline(s.time_pos, s.duration);
    // Taskbar progress only while paused (a moving bar during playback is distracting).
    if (ch & (core::kChangedPause | core::kChangedFile | core::kChangedSeek)) {
        if (s.loaded && s.paused && s.duration > 0)
            taskbar_->set_progress(platform::TaskbarProgress::Paused, s.time_pos / s.duration);
        else
            taskbar_->set_progress(platform::TaskbarProgress::None);
    }
}

void MainWindow::on_media_button(platform::MediaButton b) {
    using B = platform::MediaButton;
    switch (b) {
    case B::Play: player_.set_pause(false); break;
    case B::Pause: player_.set_pause(true); break;
    case B::PlayPause: execute(core::Action::PlayPause); break;
    case B::Stop: execute(core::Action::Stop); break;
    case B::Next: execute(core::Action::Next); break;
    case B::Previous: execute(core::Action::Previous); break;
    }
}

void MainWindow::notify_previous_crash() {
    osd(L"Restarted", L"DVEXO closed unexpectedly last time. A crash report was saved locally.");
}

void MainWindow::osd(const std::wstring& text, const std::wstring& caption) {
    // The overlay may not exist yet (it is created after the first video frame); keep the latest
    // message and show it once the overlay is up.
    if (!overlay_) {
        pending_osd_ = {text, caption};
        return;
    }
    overlay_->flash_osd(text, caption);
    SetTimer(hwnd_, 3 /*kTimerOsd*/, 100, nullptr);
}

} // namespace dvexo::app
