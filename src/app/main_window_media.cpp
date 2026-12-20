#include "app/main_window.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>

namespace dvexo::app {
namespace {

double ms_since_start_media() {
    FILETIME create, exit_t, kernel, user, now;
    GetProcessTimes(GetCurrentProcess(), &create, &exit_t, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    auto to64 = [](FILETIME f) { return (static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return static_cast<double>(to64(now) - to64(create)) / 10000.0;
}

constexpr const wchar_t* kMediaExts[] = {
    // video
    L"mp4", L"m4v", L"mkv", L"webm", L"avi", L"mov", L"wmv", L"flv", L"ts", L"m2ts", L"mts", L"mpg", L"mpeg",
    L"vob", L"3gp", L"ogv", L"rm", L"rmvb", L"asf", L"divx",
    // audio
    L"mp3", L"flac", L"wav", L"m4a", L"aac", L"ogg", L"opus", L"wma", L"alac", L"ape", L"aiff", L"wv", L"mka",
    // image
    L"jpg", L"jpeg", L"png", L"gif", L"bmp", L"webp", L"tif", L"tiff", L"heic", L"heif", L"avif"};

} // namespace

bool MainWindow::is_media_file(const std::filesystem::path& p) {
    const std::wstring ext = extension_of(p.wstring());
    return std::any_of(std::begin(kMediaExts), std::end(kMediaExts), [&](const wchar_t* e) { return ext == e; });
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
    if (!settings_store_) return;
    const auto& s = player_.state();
    if (player_.valid()) {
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
    t_open_called_ = ms_since_start_media();
    if (!engine_started_ || !player_.valid()) {
        pending_open_ = in;
        return;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& f : in) {
        std::error_code ec;
        if (std::filesystem::is_directory(f, ec)) {
            // A folder: play every media file inside (natural order), non-recursive.
            auto pl = core::Playlist::from_folder(f / L"_", &MainWindow::is_media_file);
            for (const auto& item : pl.items())
                if (item.filename() != L"_") files.push_back(item);
        } else {
            files.push_back(f);
        }
    }
    if (files.empty()) return;
    save_resume();
    if (files.size() == 1) {
        // Single file: auto-playlist from its folder (next/previous work like in Explorer).
        playlist_ = core::Playlist::from_folder(files.front(), &MainWindow::is_media_file);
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
    SHAddToRecentDocs(SHARD_PATHW, file.c_str());
    push_model();
}

void MainWindow::on_file_loaded() {
    if (pending_resume_) {
        overlay_->flash_osd(ui::format_time(*pending_resume_), L"Resumed \u00B7 press Home to start over");
        SetTimer(hwnd_, 3, 100, nullptr);
        pending_resume_.reset();
    }
    update_timers();
    push_model();
}

void MainWindow::on_playback_ended() {
    const auto& s = player_.state();
    if (store_ && !s.path.empty()) store_->forget_position(s.path);
    if (!player_.last_end_error().empty()) {
        overlay_->flash_osd(L"Can't play this file", widen(player_.last_end_error()));
        SetTimer(hwnd_, 3, 100, nullptr);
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
    for (const wchar_t* e : kMediaExts) media_spec += std::wstring(media_spec.empty() ? L"" : L";") + L"*." + e;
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
