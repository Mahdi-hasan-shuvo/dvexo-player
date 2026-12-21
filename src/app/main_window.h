#pragma once
// MainWindow: the player's top-level window. Owns the mpv player, the overlay and the
// per-user state, and maps input → Action → playback. Split across:
//   main_window.cpp          window, messages, input
//   main_window_actions.cpp  Action execution, menus
//   main_window_media.cpp    opening files, playlist, resume, settings persistence
//   main_window_image.cpp    image viewer          main_window_preview.cpp   seek-bar previews
//   main_window_sections.cpp section pages         main_window_settings.cpp  settings page
#include "app/dup_selection.h"
#include "core/media_store.h"
#include "imageview/wic_decoder.h"
#include "core/mpv_player.h"
#include "core/playlist.h"
#include "core/settings.h"
#include "core/shortcuts.h"
#include "platform/single_instance.h"
#include "platform/smtc.h"
#include "platform/taskbar.h"
#include "ui/graphics.h"
#include "ocr/ocr_types.h"
#include "ui/overlay.h"
#include "ui/image_view.h"
#include "ui/sections.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <set>
#include <mutex>
#include <thread>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <windows.h>

namespace dvexo::worker {
class WorkerClient;
struct WorkerEvent;
}  // namespace dvexo::worker

namespace dvexo::app {

// One background thread (COM MTA) for blocking work the UI must not wait on: worker IPC sends,
// image decodes, OCR language queries. Tasks run in order; the destructor drains nothing.
class TaskQueue {
public:
    TaskQueue();
    ~TaskQueue();
    void post(std::function<void()> fn);

private:
    void run();
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> q_;
    bool stop_ = false;
    std::thread thread_;
};

struct LaunchOptions {
    std::vector<std::filesystem::path> files;
    std::filesystem::path data_root;    // --data-root <dir>: isolated test instance
    std::filesystem::path perf_report;  // --perf-report <file>: write startup metrics as JSON
    bool perf_exit = false;             // --perf-exit: quit after first frame (or 3 s idle)
    bool perf_full = false;             // --perf-full: + 10 s playback CPU/RAM and 10 seek latencies
};

class MainWindow {
public:
    static constexpr const wchar_t* kClassName = platform::kMainWindowClass;

    explicit MainWindow(LaunchOptions options);
    ~MainWindow();
    bool create(int show_cmd);
    void open_files(const std::vector<std::filesystem::path>& files);  // also used by forwarded launches
    HWND hwnd() const { return hwnd_; }
    void notify_previous_crash();  // friendly note after an unexpected exit
    void osd(const std::wstring& text, const std::wstring& caption = {});  // null-safe OSD badge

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
    void show_model(const ui::ViewModel& vm);
    void set_fullscreen(bool on);
    void set_always_on_top(bool on);
    void set_mini_player(bool on);
    void apply_dark_title_bar();
    void write_perf_report();
    // main_window_perf.cpp: scripted benchmark used by tests/perf.
    void perf_on_first_frame();
    void perf_on_restart();
    void perf_step();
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

    // Windows integration (SMTC, taskbar), updated from on_mpv_events.
    void init_shell_integration();
    void update_shell_integration(uint32_t changed);
    void on_media_button(platform::MediaButton b);

    // main_window_ocr.cpp: text capture from the current frame.
    void start_text_capture();
    void on_region_selected(const ui::RectF& r);
    void on_ocr_done(LPARAM result);
    [[nodiscard]] ui::RectF video_rect() const;  // where the video is drawn (DIPs)
    void show_ocr_result(const std::wstring& language, const std::vector<std::wstring>& lines,
                         const std::wstring& error);
    bool launch_ocr(std::shared_ptr<const core::RawFrame> frame, std::optional<ocr::RectI> region, bool for_page);

    // main_window_sections.cpp: section navigation and the Duplicates / Text capture / Audio pages.
    void switch_section(ui::Section s);
    [[nodiscard]] bool on_page() const { return sections_ && sections_->on_page(); }
    void on_section_event(const ui::SectionEvent& ev);
    bool on_page_key(WPARAM vk, bool ctrl);
    void on_worker_event(worker::WorkerEvent* ev);
    void on_image_ready(LPARAM lp);
    void worker_send(std::string type, nlohmann::json params, std::function<void(int64_t)> on_sent = {});
    void worker_send_kind(std::string type, nlohmann::json params, int kind, int64_t key = 0);
    void on_worker_sent(LPARAM lp);
    void on_ocr_langs(LPARAM lp);
    void dupes_choose_and_scan();
    void dupes_start_scan(std::vector<std::filesystem::path> roots);
    void dupes_on_progress(const nlohmann::json& d);
    void dupes_on_result(const nlohmann::json& d);
    void dupes_on_action_result(const nlohmann::json& d);
    void dupes_request_thumbs();
    void dupes_confirm_recycle(std::vector<std::pair<int, int>> items);
    void dupes_recycle_next();
    void dupes_recycle_done(bool ok, const std::wstring& reason, bool gone = false);
    void dupes_recycle_finish();
    void dupes_update_summary();
    void dupes_pause_scan(bool pause);
    void dupes_thumb_done(int64_t key, bool ok);
    ui::DupGroupVm dup_group_vm(int view_group) const;
    ui::DupItemVm dup_item_vm(int view_group, int item) const;
    void report_error(const char* what) noexcept;  // an unexpected error: log it, tell the user, carry on
    void push_dupes();
    void ocr_page_capture();
    void ocr_page_open_image();
    void ocr_page_load(const std::filesystem::path& file);
    void ocr_page_run();
    void on_page_ocr_done(const std::wstring& language, const std::vector<std::wstring>& lines,
                          const std::vector<ui::RectF>& boxes, const std::wstring& error);
    void push_ocr_page();
    void refresh_audio_meta();
    void push_audio_page();
    void sync_nav_chrome(bool shown);

    // main_window_image.cpp: the image viewer.
    static bool is_image_file(const std::filesystem::path& p);
    static bool is_av_file(const std::filesystem::path& p);
    void open_image(const std::filesystem::path& file);
    void show_image_view();
    void request_image_pixels(uint64_t gen, bool full);
    void on_viewer_image(LPARAM lp);
    void on_image_animation_tick();
    void show_image_error(const std::filesystem::path& file);
    void leave_image_mode();
    void after_image_view_change();
    void step_image(int dir);
    bool execute_image_action(core::Action a);
    bool on_image_key(WPARAM vk, bool ctrl);
    bool on_image_mouse(UINT msg, float x, float y);
    void fill_image_model(ui::ViewModel& vm) const;
    void show_image_info();

    // main_window_preview.cpp: frames shown while hovering the seek bar.
    static constexpr int kSeekPreviewKind = 4;  // ReqKind::SeekPreview in main_window_sections.cpp
    void preview_hover(double seconds);
    void preview_end();  // pointer left the seek bar
    void preview_reset();
    void preview_pump();
    void on_preview_file(const std::filesystem::path& file);
    void on_preview_image(LPARAM lp);

    // main_window_settings.cpp
    void settings_opened();
    void push_settings();
    void on_settings_event(const ui::SectionEvent& ev);
    void run_settings_button(int id);
    void on_settings_char(wchar_t c);
    void on_cache_size(uint64_t bytes);

    static double ms_since_start();  // since process creation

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
    std::unique_ptr<ui::SectionsView> sections_;
    bool nav_pressed_ = false;  // player section: a press that started on the nav
    std::unique_ptr<TaskQueue> tasks_;   // worker IPC + user-initiated decodes (short, in order)
    std::unique_ptr<TaskQueue> thumbs_;  // thumbnails and full-size pictures (slower decodes)
    bool cancel_pending_ = false;
    std::shared_ptr<worker::WorkerClient> worker_;

    // Duplicate finder (results from worker.exe; files are only touched through dupes.action).
    std::vector<DupGroup> dup_groups_;
    ui::DupesVm dupes_vm_;
    std::vector<std::filesystem::path> scan_roots_;
    int64_t scan_req_ = -1, action_req_ = -1;
    std::vector<int> dup_view_map_;  // page group index -> dup_groups_ index
    std::vector<std::pair<int, int>> pending_recycle_;  // confirmed files, moved one at a time
    size_t recycle_next_ = 0;                           // next entry of pending_recycle_
    int recycle_ok_ = 0, recycle_worker_errors_ = 0;    // worker errors in a row
    std::vector<std::wstring> recycle_failures_;        // "path: reason", shown until dismissed
    std::wstring scan_summary_;                         // summary line without the group count
    int64_t next_thumb_key_ = 1ll << 32;
    std::set<int64_t> thumbs_loading_, thumbs_failed_;  // thumbnail keys
    int64_t last_error_ms_ = 0;

    // Image viewer.
    std::unique_ptr<ui::ImageView> image_view_;
    std::unique_ptr<imageview::AnimationDecoder> anim_;
    bool image_mode_ = false;
    std::filesystem::path image_path_;
    int image_w_ = 0, image_h_ = 0;
    std::atomic<uint64_t> image_gen_{0};  // read by the decode task to skip stale work
    bool image_full_requested_ = false;
    bool image_fallback_ = false;  // mpv is trying a picture Windows could not decode
    bool image_drag_ = false;
    float drag_x_ = 0, drag_y_ = 0;

    // Seek previews.
    struct PreviewFrame {
        int64_t slot;
        int w, h;
        std::vector<uint8_t> bgra;
    };
    std::list<PreviewFrame> preview_cache_;  // most recent first
    std::filesystem::path preview_path_;
    double preview_step_ = 1;
    int64_t preview_slot_ = -1, preview_sent_slot_ = -1, preview_shown_slot_ = -100;
    uint64_t preview_gen_ = 0, preview_sent_gen_ = 0;
    bool preview_busy_ = false;

    // Settings page.
    std::wstring settings_query_;
    int settings_confirm_ = 0;   // row waiting for a second click
    int64_t cache_bytes_ = -1;   // -1: being measured

    std::vector<double> bookmarks_;  // of the current file, for the seek bar
    void refresh_bookmarks();

    // Text capture page.
    std::shared_ptr<const core::RawFrame> ocr_page_frame_;
    ui::OcrVm ocr_vm_;
    std::optional<ocr::RectI> ocr_page_region_;
    bool ocr_langs_requested_ = false;

    // Audio page.
    std::wstring audio_artist_, audio_album_, audio_format_;
    bool audio_art_ = false;
    core::MpvPlayer player_;
    core::Playlist playlist_;
    std::unique_ptr<core::MediaStore> store_;
    std::unique_ptr<platform::MediaControls> smtc_;
    std::unique_ptr<platform::Taskbar> taskbar_;
    platform::ThumbIcons thumb_icons_{};
    std::optional<std::pair<std::wstring, std::wstring>> pending_osd_;
    std::optional<core::RawFrame> capture_frame_;
    bool capture_resume_ = false;  // we paused for capture: resume on cancel
    std::vector<std::wstring> ocr_lines_;
    std::thread ocr_thread_;
    std::thread clip_thread_;
    std::atomic<bool> clip_cancel_{false};
    void export_clip();
    void on_clip_done(LPARAM result);
    std::unique_ptr<core::SettingsStore> settings_store_;
    core::Settings settings_;
    core::ShortcutMap shortcuts_ = core::ShortcutMap::defaults();
    std::atomic<bool> mpv_wakeup_pending_{false};
    bool engine_started_ = false;
    bool volume_seen_ = false;  // mpv has reported the volume at least once
    bool gfx_deferred_ = false;  // graphics start after the first video frame
    bool startup_done_ = false;  // WM_APP_START_ENGINE handled; earlier opens are queued
    LPARAM pending_viewer_image_ = 0;  // decoded before the graphics were ready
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
    int perf_stage_ = 0;
    double perf_cpu_start_ = 0, perf_wall_start_ = 0, perf_cpu_percent_ = 0;
    double perf_play_pws_mb_ = 0, perf_play_private_mb_ = 0;
    double perf_seek_sent_ = 0;
    std::vector<double> perf_seek_ms_;
};

} // namespace dvexo::app
