#include "app/main_window.h"

#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"
#include "platform/shell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include <shlobj.h>

namespace dvexo::app {
namespace {

using core::Action;

enum MenuId { kMenuSpeed = 1, kMenuSubs, kMenuAudio, kMenuMore, kMenuPlaylist };

// "More" menu tags.
enum MoreTag : int64_t {
    kMoreOpenFile = 1, kMoreOpenFolder, kMoreAlwaysOnTop, kMoreMini, kMoreAbLoop, kMoreScreenshot,
    kMoreScreenshotNoSubs, kMoreMediaInfo, kMoreShuffle, kMoreRepeat, kMoreRemaining, kMoreHwdec, kMoreBookmark, kMoreExportClip,
    kMoreCopySub, kMoreSettings, kMoreShowInFolder, kMoreImageText, kMoreImageInfo, kMoreImageFit, kMoreImageActual,
    kMoreImageFill, kMoreImageWidth,
};

constexpr std::array<double, 12> kSpeedPresets = {0.25, 0.5, 0.75, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0};

double next_speed(double cur, bool up) {
    // Fine 0.05 steps near 1×, coarser further out; within 0.1..8.
    const double step = cur < 0.5 ? 0.05 : cur < 2.0 ? 0.1 : cur < 4.0 ? 0.25 : 0.5;
    double v = up ? cur + step : cur - step;
    v = std::round(v * 100.0) / 100.0;
    return std::clamp(v, 0.1, 8.0);
}

std::wstring hint(const core::ShortcutMap& m, Action a) {
    auto cs = m.chords(a);
    return cs.empty() ? L"" : widen(core::format_chord(cs.front()));
}

std::wstring track_label(const core::Track& t) {
    std::wstring s = widen(t.title.empty() ? (t.lang.empty() ? "Track " + std::to_string(t.id) : t.lang)
                                           : t.title);
    if (!t.title.empty() && !t.lang.empty()) s += L" \u00B7 " + widen(t.lang);
    if (t.external) s += L" \u00B7 file";
    return s;
}

} // namespace

void MainWindow::show_speed_osd() {
    osd(ui::format_speed(player_.state().speed), L"Speed");
}

void MainWindow::show_volume_osd() {
    const auto& s = player_.state();
    osd(s.mute ? L"Muted" : std::format(L"{:.0f}%", s.volume),
                        s.volume > 100 && !s.mute ? L"Volume boost" : L"Volume");
}

void MainWindow::execute(Action a) {
    if (!overlay_ || execute_image_action(a)) return;
    const auto& s = player_.state();
    switch (a) {
    case Action::None: break;
    case Action::PlayPause:
        if (s.eof && s.loaded) player_.seek_absolute(0, false);
        player_.toggle_pause();
        push_model();
        break;
    case Action::Stop:
        save_resume();
        player_.stop();
        break;
    case Action::SeekForward: player_.seek_relative(settings_.seek_small_s); break;
    case Action::SeekBack: player_.seek_relative(-settings_.seek_small_s); break;
    case Action::SeekForwardLarge:
        player_.seek_relative(settings_.seek_large_s);
        osd(std::format(L"+{:.0f} s", settings_.seek_large_s));
        break;
    case Action::SeekBackLarge:
        player_.seek_relative(-settings_.seek_large_s);
        osd(std::format(L"\u2212{:.0f} s", settings_.seek_large_s));
        break;
    case Action::FrameNext: player_.frame_step(true); break;
    case Action::FramePrev: player_.frame_step(false); break;
    case Action::SpeedUp:
    case Action::SpeedDown: {
        const double v = next_speed(s.speed, a == Action::SpeedUp);
        player_.set_speed(v);
        osd(ui::format_speed(v), L"Speed");
        break;
    }
    case Action::SpeedReset:
        player_.set_speed(1.0);
        osd(ui::format_speed(1.0), L"Speed");
        break;
    case Action::VolumeUp:
    case Action::VolumeDown: {
        const double v = std::clamp(s.volume + (a == Action::VolumeUp ? 5.0 : -5.0), 0.0, 200.0);
        if (s.mute) player_.set_mute(false);
        player_.set_volume(v);
        osd(std::format(L"{:.0f}%", v), v > 100 ? L"Volume boost" : L"Volume");
        break;
    }
    case Action::Mute:
        player_.set_mute(!s.mute);
        osd(!s.mute ? L"Muted" : std::format(L"{:.0f}%", s.volume), L"Volume");
        break;
    case Action::Fullscreen: set_fullscreen(!fullscreen_); break;
    case Action::ExitFullscreen:
        if (fullscreen_) set_fullscreen(false);
        else if (mini_) set_mini_player(false);
        break;
    case Action::AlwaysOnTop:
        set_always_on_top(!settings_.always_on_top);
        osd(settings_.always_on_top ? L"On top" : L"Normal", L"Window");
        break;
    case Action::MiniPlayer: set_mini_player(!mini_); break;
    case Action::Next:
        if (auto n = playlist_.next(true)) play_index(*n);
        break;
    case Action::Previous:
        // Restart the current item if we're more than 3 s in (common player convention).
        if (s.time_pos > 3.0) player_.seek_absolute(0, false);
        else if (auto p = playlist_.previous()) play_index(*p);
        break;
    case Action::OpenFile: open_dialog(false); break;
    case Action::OpenFolder: open_dialog(true); break;
    case Action::CycleAudio: cycle_track(core::TrackType::Audio); break;
    case Action::CycleSubtitle: cycle_track(core::TrackType::Sub); break;
    case Action::SubDelayPlus:
    case Action::SubDelayMinus: {
        const double d = s.sub_delay + (a == Action::SubDelayPlus ? 0.1 : -0.1);
        player_.set_sub_delay(d);
        osd(std::format(L"{:+.1f} s", d), L"Subtitle delay");
        break;
    }
    case Action::AbLoop:
        if (ab_state_ == 0) {
            player_.set_ab_loop(s.time_pos, std::nullopt);
            ab_state_ = 1;
            osd(L"A " + ui::format_time(s.time_pos), L"Loop start");
        } else if (ab_state_ == 1) {
            player_.set_ab_loop(s.ab_a, s.time_pos);
            ab_state_ = 2;
            osd(L"A\u2013B", L"Looping");
        } else {
            player_.set_ab_loop(std::nullopt, std::nullopt);
            ab_state_ = 0;
            osd(L"Off", L"A\u2013B loop");
        }
        break;
    case Action::ChapterNext:
        if (!s.chapters.empty()) player_.set_chapter(std::min<int>(s.chapter + 1, static_cast<int>(s.chapters.size()) - 1));
        break;
    case Action::ChapterPrev:
        if (!s.chapters.empty()) player_.set_chapter(std::max(0, s.chapter - 1));
        break;
    case Action::Screenshot: screenshot(true); break;
    case Action::ScreenshotNoSubs: screenshot(false); break;
    case Action::MediaInfo: show_media_info(); break;
    case Action::CopySubtitle: {
        const std::string sub = player_.get_string("sub-text");
        if (sub.empty()) osd(L"No subtitle", L"Copy");
        else {
            copy_text_to_clipboard(widen(sub));
            osd(L"Copied", L"Subtitle line");
        }
        break;
    }
    case Action::MarkIn:
        mark_in_ = s.time_pos;
        osd(L"In " + ui::format_time(s.time_pos), L"Clip");
        push_model();
        break;
    case Action::MarkOut:
        mark_out_ = s.time_pos;
        osd(L"Out " + ui::format_time(s.time_pos), L"Clip");
        push_model();
        break;
    case Action::AddBookmark:
        if (store_ && s.loaded) {
            store_->add_bookmark(s.path, s.time_pos, "");
            osd(ui::format_time(s.time_pos), L"Bookmark added");
            refresh_bookmarks();
            push_model();
        }
        break;
    case Action::ToggleShuffle:
        playlist_.set_shuffle(!playlist_.shuffle());
        osd(playlist_.shuffle() ? L"On" : L"Off", L"Shuffle");
        break;
    case Action::CycleRepeat: {
        using R = core::RepeatMode;
        const R next = playlist_.repeat() == R::Off ? R::All : playlist_.repeat() == R::All ? R::One : R::Off;
        playlist_.set_repeat(next);
        player_.set_loop_file(next == R::One);
        osd(next == R::Off ? L"Off" : next == R::All ? L"All" : L"One", L"Repeat");
        break;
    }
    case Action::Playlist: open_menu_for(ui::ButtonId::Playlist, {}); break;
    case Action::CaptureText:
        if (on_page()) {  // pages own the pointer: use the Text capture page instead of the overlay
            switch_section(ui::Section::Ocr);
            ocr_page_capture();
        } else {
            start_text_capture();
        }
        break;
    case Action::ExportClip: export_clip(); break;
    case Action::Duplicates: switch_section(ui::Section::Duplicates); break;
    case Action::Settings: switch_section(ui::Section::Settings); break;
    case Action::Quit: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
    case Action::kCount: break;
    }
}

void MainWindow::cycle_track(core::TrackType type) {
    const auto& s = player_.state();
    std::vector<const core::Track*> list;
    for (const auto& t : s.tracks)
        if (t.type == type) list.push_back(&t);
    if (list.empty()) {
        osd(L"None", type == core::TrackType::Sub ? L"Subtitles" : L"Audio");
        return;
    }
    // Order: track1 → track2 → ... → off (subs only) → track1.
    int cur = -1;
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i]->selected) cur = static_cast<int>(i);
    int next = cur + 1;
    const bool allow_off = type == core::TrackType::Sub;
    std::wstring label;
    if (next >= static_cast<int>(list.size())) {
        if (allow_off) {
            player_.select_track(type, 0);
            label = L"Off";
        } else {
            player_.select_track(type, list[0]->id);
            label = track_label(*list[0]);
        }
    } else {
        player_.select_track(type, list[static_cast<size_t>(next)]->id);
        label = track_label(*list[static_cast<size_t>(next)]);
    }
    osd(label, type == core::TrackType::Sub ? L"Subtitles" : L"Audio");
}

void MainWindow::open_menu_for(ui::ButtonId id, const ui::RectF& anchor) {
    const auto& s = player_.state();
    ui::Menu m;
    switch (id) {
    case ui::ButtonId::Speed:
        m.id = kMenuSpeed;
        m.title = L"PLAYBACK SPEED";
        for (double v : kSpeedPresets)
            m.items.push_back({ui::format_speed(v), v == 1.0 ? L"Normal" : L"", std::abs(s.speed - v) < 1e-3, true,
                               false, static_cast<int64_t>(std::lround(v * 100))});
        break;
    case ui::ButtonId::Subtitles:
    case ui::ButtonId::Audio: {
        const bool subs = id == ui::ButtonId::Subtitles;
        m.id = subs ? kMenuSubs : kMenuAudio;
        m.title = subs ? L"SUBTITLES" : L"AUDIO";
        const auto type = subs ? core::TrackType::Sub : core::TrackType::Audio;
        bool any_selected = false;
        for (const auto& t : s.tracks)
            if (t.type == type) {
                m.items.push_back({track_label(t), widen(t.codec), t.selected, true, false, t.id});
                any_selected |= t.selected;
            }
        if (subs) m.items.insert(m.items.begin(), {L"Off", L"", !any_selected, true, false, 0});
        break;
    }
    case ui::ButtonId::Playlist: {
        m.id = kMenuPlaylist;
        m.title = std::format(L"UP NEXT \u00B7 {} ITEMS", playlist_.size());
        const auto cur = playlist_.current_index().value_or(0);
        // Show a window of items around the current one.
        const size_t first = cur > 3 ? cur - 3 : 0;
        for (size_t i = first; i < playlist_.size() && m.items.size() < 12; ++i)
            m.items.push_back({playlist_.items()[i].filename().wstring(), L"", i == cur, true, false,
                               static_cast<int64_t>(i)});
        break;
    }
    case ui::ButtonId::More:
    default:
        m.id = kMenuMore;
        if (image_mode_) {
            using F = imageview::FitMode;
            const F mode = image_view_ ? image_view_->mode() : F::Fit;
            m.items = {
                {L"Open file\u2026", hint(shortcuts_, Action::OpenFile), false, true, false, kMoreOpenFile},
                {L"Open folder\u2026", hint(shortcuts_, Action::OpenFolder), false, true, false, kMoreOpenFolder},
                {L"Show in folder", L"", false, true, false, kMoreShowInFolder},
                {L"Fit to window", L"0", mode == F::Fit, true, true, kMoreImageFit},
                {L"Actual size", L"1", mode == F::Actual, true, false, kMoreImageActual},
                {L"Fill window", L"", mode == F::Fill, true, false, kMoreImageFill},
                {L"Fit width", L"", mode == F::FitWidth, true, false, kMoreImageWidth},
                {L"Read text", hint(shortcuts_, Action::CaptureText), false, true, true, kMoreImageText},
                {L"Image info", hint(shortcuts_, Action::MediaInfo), false, true, false, kMoreImageInfo},
                {L"Always on top", hint(shortcuts_, Action::AlwaysOnTop), settings_.always_on_top, true, true,
                 kMoreAlwaysOnTop},
                {L"Settings", hint(shortcuts_, Action::Settings), false, true, false, kMoreSettings},
            };
            break;
        }
        m.items = {
            {L"Open file\u2026", hint(shortcuts_, Action::OpenFile), false, true, false, kMoreOpenFile},
            {L"Open folder\u2026", hint(shortcuts_, Action::OpenFolder), false, true, false, kMoreOpenFolder},
            {L"Always on top", hint(shortcuts_, Action::AlwaysOnTop), settings_.always_on_top, true, true,
             kMoreAlwaysOnTop},
            {L"Mini player", hint(shortcuts_, Action::MiniPlayer), mini_, s.loaded, false, kMoreMini},
            {L"A\u2013B loop", hint(shortcuts_, Action::AbLoop), ab_state_ != 0, s.loaded, true, kMoreAbLoop},
            {L"Shuffle", hint(shortcuts_, Action::ToggleShuffle), playlist_.shuffle(), true, false, kMoreShuffle},
            {L"Repeat", hint(shortcuts_, Action::CycleRepeat), playlist_.repeat() != core::RepeatMode::Off, true,
             false, kMoreRepeat},
            {L"Screenshot", hint(shortcuts_, Action::Screenshot), false, s.loaded && s.has_video, true,
             kMoreScreenshot},
            {L"Screenshot without subtitles", hint(shortcuts_, Action::ScreenshotNoSubs), false,
             s.loaded && s.has_video, false, kMoreScreenshotNoSubs},
            {L"Copy subtitle line", hint(shortcuts_, Action::CopySubtitle), false, s.loaded, false, kMoreCopySub},
            {L"Add bookmark", hint(shortcuts_, Action::AddBookmark), false, s.loaded, false, kMoreBookmark},
            {L"Show remaining time", L"", settings_.show_remaining_time, true, true, kMoreRemaining},
            {L"Hardware decoding", L"", settings_.hwdec, true, false, kMoreHwdec},
            {L"Export clip (lossless)", hint(shortcuts_, Action::ExportClip), false,
             s.loaded && mark_in_.has_value() && mark_out_.has_value(), true, kMoreExportClip},
            {L"Media info", hint(shortcuts_, Action::MediaInfo), false, s.loaded, false, kMoreMediaInfo},
            {L"Show in folder", L"", false, s.loaded, false, kMoreShowInFolder},
            {L"Settings", hint(shortcuts_, Action::Settings), false, true, true, kMoreSettings},
        };
        break;
    }
    if (m.items.empty()) return;
    ui::RectF a = anchor;
    if (a.w == 0 && a.h == 0) {  // keyboard / context menu: anchor at the pointer or bottom-right
        RECT rc;
        GetClientRect(hwnd_, &rc);
        if (a.x == 0 && a.y == 0) a = {dip(rc.right) - 140, dip(rc.bottom) - 60, 1, 1};
    }
    overlay_->open_menu(m, a);
}

void MainWindow::on_menu_pick(int menu_id, int64_t tag) {
    switch (menu_id) {
    case kMenuSpeed:
        player_.set_speed(static_cast<double>(tag) / 100.0);
        break;
    case kMenuSubs: player_.select_track(core::TrackType::Sub, tag); break;
    case kMenuAudio: player_.select_track(core::TrackType::Audio, tag); break;
    case kMenuPlaylist: play_index(static_cast<size_t>(tag)); break;
    case 90 /*kMenuOcr*/: {
        std::wstring text;
        for (size_t i = 0; i < ocr_lines_.size(); ++i) {
            if (i) text += tag == 2 ? L" " : L"\r\n";
            text += ocr_lines_[i];
        }
        copy_text_to_clipboard(text);
        osd(L"Copied", tag == 2 ? L"Text as one line" : L"Text");
        break;
    }
    case kMenuMore:
        switch (tag) {
        case kMoreOpenFile: execute(Action::OpenFile); break;
        case kMoreSettings: execute(Action::Settings); break;
        case kMoreShowInFolder: {
            const auto& f = image_mode_ ? image_path_ : player_.state().path;
            if (!platform::show_in_folder(f)) osd(L"Couldn't open the folder", f.filename().wstring());
            break;
        }
        case kMoreImageText: execute(Action::CaptureText); break;
        case kMoreImageInfo: execute(Action::MediaInfo); break;
        case kMoreImageFit:
        case kMoreImageActual:
        case kMoreImageFill:
        case kMoreImageWidth:
            if (!image_view_) break;
            image_view_->set_mode(tag == kMoreImageFit      ? imageview::FitMode::Fit
                                  : tag == kMoreImageActual ? imageview::FitMode::Actual
                                  : tag == kMoreImageFill   ? imageview::FitMode::Fill
                                                            : imageview::FitMode::FitWidth);
            after_image_view_change();
            break;
        case kMoreExportClip: execute(Action::ExportClip); break;
        case kMoreOpenFolder: execute(Action::OpenFolder); break;
        case kMoreAlwaysOnTop: execute(Action::AlwaysOnTop); break;
        case kMoreMini: execute(Action::MiniPlayer); break;
        case kMoreAbLoop: execute(Action::AbLoop); break;
        case kMoreShuffle: execute(Action::ToggleShuffle); break;
        case kMoreRepeat: execute(Action::CycleRepeat); break;
        case kMoreScreenshot: execute(Action::Screenshot); break;
        case kMoreScreenshotNoSubs: execute(Action::ScreenshotNoSubs); break;
        case kMoreCopySub: execute(Action::CopySubtitle); break;
        case kMoreBookmark: execute(Action::AddBookmark); break;
        case kMoreMediaInfo: execute(Action::MediaInfo); break;
        case kMoreRemaining:
            settings_.show_remaining_time = !settings_.show_remaining_time;
            push_model();
            break;
        case kMoreHwdec:
            settings_.hwdec = !settings_.hwdec;
            player_.set_hwdec(settings_.hwdec);
            osd(settings_.hwdec ? L"On" : L"Off", L"Hardware decoding");
            break;
        }
        break;
    }
}

void MainWindow::screenshot(bool with_subs) {
    const auto& s = player_.state();
    if (!s.loaded || !s.has_video) return;
    PWSTR pics = nullptr;
    std::filesystem::path dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pics))) dir = std::filesystem::path(pics) / L"DVEXO";
    CoTaskMemFree(pics);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::wstring stem = s.path.stem().wstring();
    const std::wstring t = ui::format_time(s.time_pos, true);
    std::wstring safe_t;
    for (wchar_t c : t) safe_t += c == L':' ? L'-' : c;
    auto file = dir / (stem + L" " + safe_t + L".png");
    for (int i = 2; std::filesystem::exists(file) && i < 1000; ++i)
        file = dir / std::format(L"{} {} ({}).png", stem, safe_t, i);
    player_.screenshot_to_file(file, with_subs);
    osd(L"Saved", L"Screenshot \u00B7 Pictures\\DVEXO");
}

void MainWindow::show_media_info() {
    const auto& s = player_.state();
    if (!s.loaded) return;
    auto p = [this](const char* prop) { return widen(player_.get_string(prop)); };
    ui::Menu m;
    m.id = 0;  // informational
    m.title = L"MEDIA INFO";
    m.width = 340;
    m.detail_w = 200;
    auto row = [&m](std::wstring label, std::wstring value) {
        if (value.find_first_not_of(L' ') != std::wstring::npos)
            m.items.push_back({std::move(label), std::move(value), false, true, false, 0, true});
    };
    row(L"Container", p("file-format"));
    row(L"Video", p("video-codec-name"));
    if (s.video_w > 0) row(L"Resolution", std::format(L"{}\u00D7{}", s.video_w, s.video_h));
    row(L"Frame rate", s.fps > 0 ? std::format(L"{:.3f}", s.fps) : L"");
    row(L"Video bitrate", p("video-bitrate").empty() ? L"" : std::format(L"{} kb/s", _wtoi(p("video-bitrate").c_str()) / 1000));
    row(L"Color", p("video-params/colormatrix") + L" " + p("video-params/primaries"));
    row(L"Pixel format", p("video-params/pixelformat"));
    if (const auto codec = p("audio-codec-name"); !codec.empty())
        row(L"Audio", codec + L" \u00B7 " + p("audio-params/channel-count") + L" ch");
    row(L"Sample rate", p("audio-params/samplerate").empty() ? L"" : p("audio-params/samplerate") + L" Hz");
    if (s.has_video) row(L"Decoder", s.hwdec_current.empty() || s.hwdec_current == "no" ? L"Software" : widen(s.hwdec_current));
    RECT rc;
    GetClientRect(hwnd_, &rc);
    // Media info reads better as a wide panel: reuse the popover, left-anchored.
    overlay_->open_menu(m, {120, dip(rc.bottom) - 64, 1, 1});
}

void MainWindow::copy_text_to_clipboard(const std::wstring& text) {
    if (!OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        memcpy(GlobalLock(mem), text.c_str(), bytes);
        GlobalUnlock(mem);
        if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
    }
    CloseClipboard();
}

} // namespace dvexo::app
