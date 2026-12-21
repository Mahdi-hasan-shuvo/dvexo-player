#include "app/main_window.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"
#include "platform/file_types.h"
#include "platform/jump_list.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>

namespace dvexo::app {

double MainWindow::ms_since_start() {
    FILETIME create, exit_t, kernel, user, now;
    GetProcessTimes(GetCurrentProcess(), &create, &exit_t, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    auto to64 = [](FILETIME f) { return (static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return static_cast<double>(to64(now) - to64(create)) / 10000.0;
}

bool MainWindow::is_media_file(const std::filesystem::path& p) {
    return platform::is_media_file(p.wstring());
}

void MainWindow::load_settings() {
    settings_store_ = std::make_unique<core::SettingsStore>(paths::settings_dir() / L"settings.json");
    settings_ = settings_store_->load();
    const auto sc = paths::settings_dir() / L"shortcuts.json";
    if (std::ifstream in(sc, std::ios::binary); in) {
        std::stringstream ss;
        ss << in.rdbuf();
        for (const auto& problem : shortcuts_.apply_json(ss.str())) log::warn("shortcuts.json: {}", problem);
    }
}

void MainWindow::save_settings() {
    if (!settings_store_ || !launch_.perf_report.empty()) return;  // benchmark runs leave settings alone
    const auto& s = player_.state();
    if (player_.valid() && volume_seen_) {  // before mpv reports its volume, state.volume is just 0
        settings_.volume = s.volume;
        if (settings_.remember_speed) settings_.speed = s.speed;
    }
    if (!fullscreen_ && !mini_) {
        WINDOWPLACEMENT wp{sizeof(wp)};
        GetWindowPlacement(hwnd_, &wp);
        const RECT& r = wp.rcNormalPosition;
        settings_.window = {r.left, r.top, r.right - r.left, r.bottom - r.top, wp.showCmd == SW_SHOWMAXIMIZED};
    }
    settings_store_->save(settings_);
}

void MainWindow::open_files(const std::vector<std::filesystem::path>& in) {
    if (in.empty()) return;
    if (!startup_done_) {
        pending_open_ = in;
        return;
    }
    t_open_called_ = ms_since_start();
    std::vector<std::filesystem::path> files;
    for (const auto& f : in) {
        std::error_code ec;
        if (std::filesystem::is_directory(f, ec)) {
            // A folder: play every media file inside (natural order), non-recursive.
            // Video and audio first; a folder with only pictures opens in the image viewer.
            const size_t before = files.size();
            for (auto* accept : {&MainWindow::is_av_file, &MainWindow::is_image_file}) {
                auto pl = core::Playlist::from_folder(f / L"_", accept);
                for (const auto& item : pl.items())
                    if (item.filename() != L"_") files.push_back(item);
                if (files.size() > before) break;
            }
        } else {
            files.push_back(f);
        }
    }
    if (files.empty()) {
        if (gfx_deferred_) {  // launched with an empty folder: no first frame will start the UI
            gfx_deferred_ = false;
            init_graphics();
        }
        osd(L"Nothing to play", L"No video, audio or pictures in that folder");
        return;
    }
    save_resume();
    if (files.size() == 1) {
        // Single file: auto-playlist from its folder (next/previous work like in Explorer).
        // Pictures stay with pictures, so music and videos don't stop at a cover image.
        playlist_ = core::Playlist::from_folder(files.front(),
                                                is_image_file(files.front()) ? &MainWindow::is_image_file
                                                                             : &MainWindow::is_av_file);
    } else {
        playlist_.set_items(files, 0);
    }
    if (const auto* cur = playlist_.current()) play_path(*cur);
}

void MainWindow::play_index(size_t index) {
    if (!playlist_.set_current(index)) return;
    save_resume();
    play_path(*playlist_.current());
}

void MainWindow::play_path(const std::filesystem::path& file) {
    if (!store_) store_ = std::make_unique<core::MediaStore>(paths::cache_dir() / L"player.db");
    preview_reset();
    image_fallback_ = false;
    if (is_image_file(file)) {
        store_->add_recent(file);
        platform::add_recent(file);
        open_image(file);
        return;
    }
    if (image_mode_) leave_image_mode();
    if (!engine_started_) start_engine();  // first video after starting with a picture
    if (!player_.valid()) return;
    refresh_bookmarks();
    double start = 0.0;
    if (settings_.resume_playback)
        if (auto pos = store_->load_position(file)) start = *pos;
    pending_resume_ = start > 0 ? std::optional<double>(start) : std::nullopt;
    mark_in_.reset();
    mark_out_.reset();
    ab_state_ = 0;
    if (!settings_.remember_speed && std::abs(player_.state().speed - 1.0) > 1e-3) player_.set_speed(1.0);
    player_.load(file, start);
    store_->add_recent(file);
    platform::add_recent(file);
    push_model();
}

void MainWindow::refresh_bookmarks() {
    bookmarks_.clear();
    const auto* cur = playlist_.current();
    if (!store_ || !cur) return;
    for (const auto& b : store_->bookmarks(*cur)) bookmarks_.push_back(b.time);
}

void MainWindow::on_file_loaded() {
    if (pending_resume_) {
        osd(ui::format_time(*pending_resume_), L"Resumed \u00B7 press Home to start over");
        pending_resume_.reset();
    }
    update_timers();
    push_model();
}

void MainWindow::on_playback_ended() {
    if (image_mode_) return;  // the video was replaced by a picture
    if (image_fallback_) {  // don't skip ahead: the user could never step back past this picture
        const auto* cur = playlist_.current();
        if (cur && !player_.last_end_error().empty()) show_image_error(*cur);
        return;
    }
    const auto& s = player_.state();
    if (store_ && !s.path.empty()) store_->forget_position(s.path);
    if (!player_.last_end_error().empty()) {
        osd(L"Can't play this file", widen(player_.last_end_error()));
    }
    if (!settings_.autoplay_next) return;
    if (auto n = playlist_.next(false)) {
        if (playlist_.repeat() == core::RepeatMode::One) return;  // mpv loops the file itself
        play_path(playlist_.items()[*n]);
    }
}

void MainWindow::save_resume() {
    if (!player_.valid() || !store_) return;
    const auto& s = player_.state();
    if (!s.loaded || s.path.empty() || s.is_image) return;
    store_->save_position(s.path, player_.query_time_pos(), s.duration);
}

void MainWindow::open_dialog(bool folder) {
    wil::com_ptr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.put())))) return;
    FILEOPENDIALOGOPTIONS opts{};
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST;
    if (folder) opts |= FOS_PICKFOLDERS;
    else opts |= FOS_ALLOWMULTISELECT;
    dlg->SetOptions(opts);
    std::wstring media_spec;
    for (auto fam : platform::kAllFamilies)
        for (auto e : platform::extensions(fam))
            media_spec += std::wstring(media_spec.empty() ? L"" : L";") + L"*." + std::wstring(e);
    const COMDLG_FILTERSPEC filters[] = {{L"Media files", media_spec.c_str()}, {L"All files", L"*.*"}};
    if (!folder) dlg->SetFileTypes(2, filters);
    if (dlg->Show(hwnd_) != S_OK) return;
    wil::com_ptr<IShellItemArray> items;
    if (FAILED(dlg->GetResults(items.put()))) return;
    DWORD n = 0;
    items->GetCount(&n);
    std::vector<std::filesystem::path> files;
    for (DWORD i = 0; i < n; ++i) {
        wil::com_ptr<IShellItem> it;
        PWSTR name = nullptr;
        if (SUCCEEDED(items->GetItemAt(i, it.put())) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
            files.emplace_back(name);
            CoTaskMemFree(name);
        }
    }
    open_files(files);
}

} // namespace dvexo::app
