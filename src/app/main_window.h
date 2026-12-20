#pragma once
// MainWindow: the player's top-level window. Owns the mpv player, the overlay and the
// per-user state, and maps input → Action → playback. Split across:
//   main_window.cpp          window, messages, input
//   main_window_actions.cpp  Action execution, menus
//   main_window_media.cpp    opening files, playlist, resume, settings persistence
#include "core/media_store.h"
#include "core/mpv_player.h"
#include "core/playlist.h"
#include "core/settings.h"
#include "core/shortcuts.h"
#include "ui/graphics.h"
#include "ui/overlay.h"

#include <atomic>
#include <thread>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

namespace dvexo::app {

struct LaunchOptions {
    std::vector<std::filesystem::path> files;
    std::filesystem::path perf_report;  // --perf-report <file>: write startup metrics as JSON
    bool perf_exit = false;             // --perf-exit: quit after first frame (or 3 s idle)
};

class MainWindow {
public:
    static constexpr const wchar_t* kClassName = L"DvexoPlayerWindow";

    explicit MainWindow(LaunchOptions options);
    ~MainWindow();
    bool create(int show_cmd);
    void open_files(const std::vector<std::filesystem::path>& files);  // also used by forwarded launches
    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK wnd_proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    // main_window.cpp
    void on_create();
    void init_graphics();
    void on_graphics_ready(bool ok);
    void start_engine();
    void on_size();
    void on_mpv_events();
    void on_key(WPARAM vk, bool down);
    void on_mouse_move(float x, float y);
    void on_mouse_button(UINT msg, float x, float y);
    void on_wheel(float x, float y, float delta);
    void on_ui_event(const ui::UiEvent& ev);
    void on_timer(UINT_PTR id);
    void poke_chrome();  // pointer activity: show chrome, restart idle timer
    void update_timers();
    void push_model();
    void set_fullscreen(bool on);
    void set_always_on_top(bool on);
    void set_mini_player(bool on);
    void apply_dark_title_bar();
    void write_perf_report();
    float dip(int px) const;

    // main_window_actions.cpp
    void execute(core::Action a);
    void open_menu_for(ui::ButtonId id, const ui::RectF& anchor);
    void on_menu_pick(int menu_id, int64_t tag);
    void show_speed_osd();
    void show_volume_osd();
    void cycle_track(core::TrackType type);
    void screenshot(bool with_subs);
    void show_media_info();
    void copy_text_to_clipboard(const std::wstring& text);

    // main_window_media.cpp
    void play_index(size_t index);
    void play_path(const std::filesystem::path& file);
    void on_file_loaded();
    void on_playback_ended();
    void save_resume();
    void open_dialog(bool folder);
    void load_settings();
    void save_settings();
    static bool is_media_file(const std::filesystem::path& p);

    LaunchOptions launch_;
    HWND hwnd_ = nullptr;
    HWND video_ = nullptr;  // disabled child hosting mpv's swapchain
    std::unique_ptr<ui::Graphics> gfx_;
    std::unique_ptr<ui::Graphics> gfx_pending_;  // being prepared on gfx_thread_
    std::thread gfx_thread_;
    std::unique_ptr<ui::Overlay> overlay_;
    core::MpvPlayer player_;
    core::Playlist playlist_;
    std::unique_ptr<core::MediaStore> store_;
    std::unique_ptr<core::SettingsStore> settings_store_;
    core::Settings settings_;
    core::ShortcutMap shortcuts_ = core::ShortcutMap::defaults();
    std::atomic<bool> mpv_wakeup_pending_{false};
    bool engine_started_ = false;
    bool gfx_deferred_ = false;
    std::vector<std::filesystem::path> pending_open_;

    bool fullscreen_ = false;
    bool mini_ = false;
    WINDOWPLACEMENT saved_placement_{sizeof(WINDOWPLACEMENT)};
    LONG_PTR saved_style_ = 0;
    bool mouse_tracking_ = false;
    POINT last_mouse_{-1, -1};
    bool cursor_hidden_ = false;
    int64_t last_resume_save_ = 0;
    std::optional<double> pending_resume_;
    std::optional<double> mark_in_, mark_out_;
    int ab_state_ = 0;  // 0 none, 1 A set, 2 A+B

    // Perf (ms since process creation).
    double t_main_ = 0, t_gfx_ready_ = 0;
    double t_window_shown_ = 0, t_engine_ready_ = 0, t_open_called_ = 0, t_first_frame_ = 0;
    bool perf_written_ = false;
};

} // namespace dvexo::app
