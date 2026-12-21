// Settings page: builds the rows from core::Settings, applies each change at once and saves it.
#include "app/main_window.h"

#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"
#include "platform/associations.h"
#include "platform/jump_list.h"
#include "platform/shell.h"

#include <algorithm>
#include <cwctype>
#include <format>
#include <fstream>

#include <shellapi.h>

namespace dvexo::app {
namespace {

using core::Action;

constexpr UINT WM_APP_CACHE_SIZE = WM_APP + 12;

enum RowId : int {
    kNoRow, kHwdec, kResume, kAutoNext, kRememberVolume, kRememberSpeed, kSmallJump, kLargeJump, kWheel, kDoubleClick,
    kRemaining, kPreviews, kSubAuto, kSubSize, kOnTop, kDefaultApps, kCacheLimit, kCacheClear, kHistoryClear,
    kOpenLogs, kShortcutsFile, kLicenses,
};

struct ShortcutLabel {
    Action action;
    const wchar_t* label;
};
constexpr ShortcutLabel kShortcutRows[] = {
    {Action::PlayPause, L"Play / pause"},
    {Action::SeekForward, L"Jump forward"},
    {Action::SeekBack, L"Jump back"},
    {Action::SeekForwardLarge, L"Large jump forward"},
    {Action::SeekBackLarge, L"Large jump back"},
    {Action::FrameNext, L"Next frame"},
    {Action::FramePrev, L"Previous frame"},
    {Action::SpeedUp, L"Faster"},
    {Action::SpeedDown, L"Slower"},
    {Action::SpeedReset, L"Normal speed"},
    {Action::VolumeUp, L"Volume up"},
    {Action::VolumeDown, L"Volume down"},
    {Action::Mute, L"Mute"},
    {Action::Fullscreen, L"Fullscreen"},
    {Action::AlwaysOnTop, L"Always on top"},
    {Action::MiniPlayer, L"Mini player"},
    {Action::Next, L"Next file"},
    {Action::Previous, L"Previous file"},
    {Action::ToggleShuffle, L"Shuffle"},
    {Action::CycleRepeat, L"Repeat"},
    {Action::OpenFile, L"Open file"},
    {Action::OpenFolder, L"Open folder"},
    {Action::CycleAudio, L"Next audio track"},
    {Action::CycleSubtitle, L"Next subtitle track"},
    {Action::SubDelayPlus, L"Subtitles later"},
    {Action::SubDelayMinus, L"Subtitles earlier"},
    {Action::AbLoop, L"A\u2013B loop"},
    {Action::ChapterNext, L"Next chapter"},
    {Action::ChapterPrev, L"Previous chapter"},
    {Action::Screenshot, L"Screenshot"},
    {Action::CaptureText, L"Capture text"},
    {Action::MarkIn, L"Clip start"},
    {Action::MarkOut, L"Clip end"},
    {Action::ExportClip, L"Export clip"},
    {Action::AddBookmark, L"Add bookmark"},
    {Action::MediaInfo, L"Media info"},
    {Action::Settings, L"Settings"},
};

std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

// The seek-preview and thumbnail cache: only *.bmp files directly inside our own folder.
template <typename Fn> void for_each_preview(Fn fn) {
    std::error_code ec;
    std::filesystem::directory_iterator it(paths::cache_dir() / L"previews", ec), end;
    while (!ec && it != end) {
        std::error_code fec;
        if (it->is_regular_file(fec) && it->path().extension() == L".bmp") fn(*it);
        it.increment(ec);
    }
}

bool open_in_shell(HWND owner, const std::filesystem::path& p) {
    return reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

std::vector<std::wstring> split_words(const std::wstring& q) {
    std::vector<std::wstring> out;
    for (size_t i = 0; i < q.size();) {
        const size_t e = std::min(q.find(L' ', i), q.size());
        if (e > i) out.push_back(lower(q.substr(i, e - i)));
        i = e + 1;
    }
    return out;
}

// Collects rows; keeps the initialisers in push_settings short.
struct Rows {
    using R = ui::SettingRow;
    using T = R::Type;
    std::vector<R> all;

    R& add(T type, int id, std::wstring label, std::wstring desc = {}) {
        R r;
        r.type = type;
        r.id = id;
        r.label = std::move(label);
        r.desc = std::move(desc);
        all.push_back(std::move(r));
        return all.back();
    }
    void header(const wchar_t* label) { add(T::Header, kNoRow, label); }
    void toggle(int id, const wchar_t* label, const wchar_t* desc, bool on) { add(T::Toggle, id, label, desc).on = on; }
    void stepper(int id, const wchar_t* label, const wchar_t* desc, std::wstring value, bool down, bool up) {
        R& r = add(T::Stepper, id, label, desc);
        r.value = std::move(value);
        r.can_down = down;
        r.can_up = up;
    }
    void button(int id, const wchar_t* label, std::wstring desc, const wchar_t* caption, bool destructive = false) {
        R& r = add(T::Button, id, label, std::move(desc));
        r.value = caption;
        r.on = destructive;
    }
    void info(const wchar_t* label, std::wstring value) { add(T::Info, kNoRow, label).value = std::move(value); }
};

} // namespace

void MainWindow::settings_opened() {
    settings_confirm_ = kNoRow;
    cache_bytes_ = -1;
    tasks_->post([hwnd = hwnd_] {
        uint64_t total = 0;
        for_each_preview([&](const std::filesystem::directory_entry& e) {
            std::error_code ec;
            const auto n = e.file_size(ec);
            if (!ec) total += n;
        });
        PostMessageW(hwnd, WM_APP_CACHE_SIZE, static_cast<WPARAM>(total), 0);
    });
    push_settings();
}

void MainWindow::on_cache_size(uint64_t bytes) {
    cache_bytes_ = static_cast<int64_t>(bytes);
    push_settings();
}

void MainWindow::push_settings() {
    if (!sections_ || sections_->section() != ui::Section::Settings) return;
    const auto& s = settings_;
    Rows rows;

    rows.header(L"PLAYBACK");
    rows.toggle(kHwdec, L"Hardware decoding", L"Uses the graphics card. Turn off only if video looks wrong.", s.hwdec);
    rows.toggle(kResume, L"Resume where you left off", L"Remembers the position in longer files.", s.resume_playback);
    rows.toggle(kAutoNext, L"Play the next file automatically", L"", s.autoplay_next);
    rows.toggle(kRememberVolume, L"Remember volume", L"", s.remember_volume);
    rows.toggle(kRememberSpeed, L"Remember speed", L"Off: every file starts at normal speed.", s.remember_speed);

    rows.header(L"CONTROLS");
    rows.stepper(kSmallJump, L"Jump", L"Left and Right arrow keys.", std::format(L"{:.0f} s", s.seek_small_s),
                 s.seek_small_s > 1, s.seek_small_s < 60);
    rows.stepper(kLargeJump, L"Large jump", L"Ctrl + arrow keys, and double-click on the sides.",
                 std::format(L"{:.0f} s", s.seek_large_s), s.seek_large_s > 5, s.seek_large_s < 300);
    {
        auto& r = rows.add(ui::SettingRow::Type::Choice, kWheel, L"Mouse wheel");
        r.options = {L"Volume", L"Seek"};
        r.selected = s.wheel == core::WheelAction::Seek ? 1 : 0;
    }
    rows.toggle(kDoubleClick, L"Double-click the sides to jump", L"Off: double-click anywhere toggles fullscreen.",
                s.double_click_seek_zones);
    rows.toggle(kRemaining, L"Show remaining time", L"", s.show_remaining_time);
    rows.toggle(kPreviews, L"Seek bar previews", L"Shows a frame while the pointer is on the seek bar.",
                s.seek_previews);

    rows.header(L"SUBTITLES");
    rows.toggle(kSubAuto, L"Load subtitle files automatically",
                L"Finds subtitles next to the video with a similar name.", s.sub_auto_load);
    rows.stepper(kSubSize, L"Text size", L"", std::to_wstring(s.sub_size), s.sub_size > 20, s.sub_size < 100);

    rows.header(L"WINDOWS");
    rows.toggle(kOnTop, L"Always on top", L"", s.always_on_top);
    rows.button(kDefaultApps, L"Default player",
                L"Registers DVEXO and opens Windows Settings, where you confirm the choice.", L"Choose\u2026");

    rows.header(L"STORAGE AND PRIVACY");
    rows.stepper(kCacheLimit, L"Preview cache limit", L"The oldest previews are removed first.",
                 std::format(L"{} MB", s.preview_cache_mb), s.preview_cache_mb > 50, s.preview_cache_mb < 2000);
    rows.button(kCacheClear, L"Preview cache",
                cache_bytes_ < 0 ? std::wstring(L"Measuring\u2026")
                                 : std::format(L"{:.1f} MB in use.", static_cast<double>(cache_bytes_) / 1e6),
                L"Clear");
    const bool confirm = settings_confirm_ == kHistoryClear;
    rows.button(kHistoryClear, L"History", L"Recent files and resume positions. Bookmarks and your files are kept.",
                confirm ? L"Click again to clear" : L"Clear", confirm);
    rows.button(kOpenLogs, L"Logs", L"Stay on this PC. DVEXO sends nothing.", L"Open folder");

    rows.header(L"SHORTCUTS");
    rows.button(kShortcutsFile, L"Change shortcuts", L"Edit shortcuts.json, then restart DVEXO.", L"Open file");
    for (const auto& k : kShortcutRows) {
        std::wstring keys;
        for (const auto& c : shortcuts_.chords(k.action))
            keys += (keys.empty() ? L"" : L"   ") + widen(core::format_chord(c));
        rows.info(k.label, keys.empty() ? std::wstring(L"Not set") : keys);
    }

    rows.header(L"ABOUT");
    rows.info(L"DVEXO Player", L"Version " DVEXO_VERSION_W);
    rows.info(L"Settings folder", paths::settings_dir().wstring());
    rows.button(kLicenses, L"Open-source licences", L"libmpv, FFmpeg and the other parts DVEXO is built on.", L"Open");

    // Keep rows that match every typed word (label, description or group), then drop empty groups.
    ui::SettingsVm vm;
    vm.query = settings_query_;
    const auto words = split_words(settings_query_);
    std::wstring group;
    bool group_added = false;
    for (auto& r : rows.all) {
        if (r.type == ui::SettingRow::Type::Header) {
            group = r.label;
            group_added = false;
            continue;
        }
        const std::wstring hay = lower(r.label + L" " + r.desc + L" " + group);
        if (!std::all_of(words.begin(), words.end(),
                         [&](const std::wstring& w) { return hay.find(w) != std::wstring::npos; }))
            continue;
        if (!group_added) {
            ui::SettingRow h;
            h.type = ui::SettingRow::Type::Header;
            h.label = group;
            vm.rows.push_back(std::move(h));
            group_added = true;
        }
        vm.rows.push_back(std::move(r));
    }
    sections_->set_settings(vm);
}

void MainWindow::on_settings_char(wchar_t c) {
    if (c == 8) {  // Backspace
        if (settings_query_.empty()) return;
        settings_query_.pop_back();
    } else if (c >= 32 && c != 127 && settings_query_.size() < 40 && !(c == L' ' && settings_query_.empty())) {
        settings_query_ += c;
    } else {
        return;
    }
    sections_->scroll_by(-1e6f);
    push_settings();
}

void MainWindow::on_settings_event(const ui::SectionEvent& ev) {
    namespace sid = ui::sid;
    auto& s = settings_;
    const int id = ev.id == sid::SetChoice ? ui::group_of(ev.tag) : static_cast<int>(ev.tag);
    if (id != settings_confirm_) settings_confirm_ = kNoRow;
    switch (ev.id) {
    case sid::SetSearchClear: settings_query_.clear(); break;
    case sid::SetToggle:
        switch (id) {
        case kHwdec:
            s.hwdec = !s.hwdec;
            player_.set_hwdec(s.hwdec);
            break;
        case kResume: s.resume_playback = !s.resume_playback; break;
        case kAutoNext: s.autoplay_next = !s.autoplay_next; break;
        case kRememberVolume: s.remember_volume = !s.remember_volume; break;
        case kRememberSpeed: s.remember_speed = !s.remember_speed; break;
        case kDoubleClick: s.double_click_seek_zones = !s.double_click_seek_zones; break;
        case kRemaining: s.show_remaining_time = !s.show_remaining_time; break;
        case kPreviews:
            s.seek_previews = !s.seek_previews;
            preview_reset();
            break;
        case kSubAuto:
            s.sub_auto_load = !s.sub_auto_load;
            player_.set_string("sub-auto", s.sub_auto_load ? "fuzzy" : "no");
            break;
        case kOnTop: set_always_on_top(!s.always_on_top); break;
        default: break;
        }
        break;
    case sid::SetStepDown:
    case sid::SetStepUp: {
        const int dir = ev.id == sid::SetStepUp ? 1 : -1;
        switch (id) {
        case kSmallJump: s.seek_small_s = std::clamp(s.seek_small_s + dir, 1.0, 60.0); break;
        case kLargeJump: s.seek_large_s = std::clamp(s.seek_large_s + dir * 5, 5.0, 300.0); break;
        case kSubSize:
            s.sub_size = std::clamp(s.sub_size + dir * 2, 20, 100);
            player_.set_string("sub-font-size", std::to_string(s.sub_size).c_str());
            break;
        case kCacheLimit: s.preview_cache_mb = std::clamp(s.preview_cache_mb + dir * 50, 50, 2000); break;
        default: break;
        }
        break;
    }
    case sid::SetChoice:
        if (id == kWheel) s.wheel = ui::item_of(ev.tag) == 1 ? core::WheelAction::Seek : core::WheelAction::Volume;
        break;
    case sid::SetButton: run_settings_button(id); break;
    default: return;
    }
    save_settings();
    push_model();
    push_settings();
}

void MainWindow::run_settings_button(int id) {
    switch (id) {
    case kDefaultApps: {
        // Keep what the installer registered (it knows which file types the user chose).
        platform::RegisterOptions o;
        o.exe = paths::exe_dir() / L"player.exe";
        const bool machine = platform::is_registered(o.exe, platform::RegistryTarget::local_machine());
        if (!machine && !platform::is_registered(o.exe)) {
            if (auto r = platform::register_app(o); !r) {
                osd(L"Couldn't register DVEXO", widen(r.error()));
                break;
            }
        }
        if (!platform::open_default_apps_settings(machine)) osd(L"Couldn't open Windows Settings", L"Default apps");
        break;
    }
    case kCacheClear:
        preview_reset();
        cache_bytes_ = -1;
        tasks_->post([hwnd = hwnd_] {
            std::vector<std::filesystem::path> files;
            for_each_preview([&](const std::filesystem::directory_entry& e) { files.push_back(e.path()); });
            uint64_t left = 0;
            for (const auto& f : files) {
                std::error_code ec;
                std::filesystem::remove(f, ec);
                if (!ec) continue;
                const auto n = std::filesystem::file_size(f, ec);  // still open somewhere
                if (!ec) left += n;
            }
            PostMessageW(hwnd, WM_APP_CACHE_SIZE, static_cast<WPARAM>(left), 0);
        });
        break;
    case kHistoryClear:
        if (settings_confirm_ != kHistoryClear) {  // first click arms, second click clears
            settings_confirm_ = kHistoryClear;
            break;
        }
        settings_confirm_ = kNoRow;
        if (!store_) store_ = std::make_unique<core::MediaStore>(paths::cache_dir() / L"player.db");
        if (!store_->clear_history()) {
            osd(L"Couldn't clear history", L"The history file is in use. Try again in a moment.");
            break;
        }
        platform::clear_recent();
        osd(L"History cleared", L"Bookmarks were kept");
        break;
    case kOpenLogs:
        if (!open_in_shell(hwnd_, paths::log_dir())) osd(L"No logs yet", L"Logs");
        break;
    case kShortcutsFile: {
        const auto file = paths::settings_dir() / L"shortcuts.json";
        std::error_code ec;
        if (!std::filesystem::exists(file, ec)) {
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream(file, std::ios::binary) << shortcuts_.to_json();
        }
        const std::wstring arg = L"\"" + file.wstring() + L"\"";  // .json often has no default app
        ShellExecuteW(hwnd_, L"open", L"notepad.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
        break;
    }
    case kLicenses:
        if (!open_in_shell(hwnd_, paths::exe_dir() / L"licenses"))
            osd(L"Licences folder not found", L"It is added by the installer");
        break;
    default: break;
    }
}

} // namespace dvexo::app
