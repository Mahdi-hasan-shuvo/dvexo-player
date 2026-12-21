#include "app/main_window.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"

#include <algorithm>
#include <fstream>

#include <dwmapi.h>
#include <psapi.h>
#include <shellapi.h>
#include <windowsx.h>

namespace dvexo::app {
namespace {

constexpr UINT WM_APP_MPV = WM_APP + 1;
constexpr UINT WM_APP_START_ENGINE = WM_APP + 2;
constexpr UINT WM_APP_GFX_READY = WM_APP + 3;
constexpr UINT WM_APP_OCR_DONE = WM_APP + 4;
constexpr UINT WM_APP_WORKER_EVENT = WM_APP + 6, WM_APP_IMAGE_READY = WM_APP + 7, WM_APP_WORKER_SENT = WM_APP + 8,
               WM_APP_OCR_LANGS = WM_APP + 9, WM_APP_VIEWER_IMAGE = WM_APP + 10, WM_APP_PREVIEW_IMAGE = WM_APP + 11,
               WM_APP_CACHE_SIZE = WM_APP + 12;
constexpr UINT_PTR kTimerUi = 1, kTimerIdle = 2, kTimerOsd = 3, kTimerResume = 4, kTimerPerfExit = 5;
constexpr const wchar_t* kVideoClass = L"DvexoVideoHost";

bool reduce_motion() {
    BOOL anim = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0);
    return !anim;
}

} // namespace

MainWindow::MainWindow(LaunchOptions options) : launch_(std::move(options)) { t_main_ = ms_since_start(); }

MainWindow::~MainWindow() {
    thumbs_.reset();
    tasks_.reset();   // joins the background thread (it may be finishing a worker send)
    worker_.reset();  // disconnects from worker.exe; the worker exits on its own when idle
    if (gfx_thread_.joinable()) gfx_thread_.join();
    if (ocr_thread_.joinable()) ocr_thread_.join();
    clip_cancel_ = true;
    if (clip_thread_.joinable()) clip_thread_.join();
    save_resume();
    player_.destroy();
    leave_image_mode();
    image_view_.reset();
    sections_.reset();
    overlay_.reset();
    gfx_.reset();
}

float MainWindow::dip(int px) const { return gfx_ ? px / gfx_->scale() : static_cast<float>(px); }

bool MainWindow::create(int show_cmd) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    static HBRUSH bg = CreateSolidBrush(ui::tokens::color::bg_colorref);
    static HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = &MainWindow::wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = bg;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    WNDCLASSEXW vc{sizeof(vc)};
    vc.lpfnWndProc = DefWindowProcW;
    vc.hInstance = inst;
    vc.hbrBackground = black;
    vc.lpszClassName = kVideoClass;
    RegisterClassExW(&vc);

    load_settings();

    // Initial size: remembered placement or 960x540 client at the system DPI, centered.
    const UINT dpi = GetDpiForSystem();
    RECT r{0, 0, MulDiv(960, dpi, 96), MulDiv(540, dpi, 96)};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    const auto& wp = settings_.window;
    if (wp.w > 200 && wp.h > 150) {
        RECT want{wp.x, wp.y, wp.x + wp.w, wp.y + wp.h};
        if (MonitorFromRect(&want, MONITOR_DEFAULTTONULL)) {  // still on a connected monitor
            x = wp.x;
            y = wp.y;
            w = wp.w;
            h = wp.h;
        }
    }

    hwnd_ = CreateWindowExW(WS_EX_ACCEPTFILES, kClassName, L"DVEXO Player", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x,
                            y, w, h, nullptr, nullptr, inst, this);
    if (!hwnd_) return false;
    if (settings_.window.maximized && show_cmd == SW_SHOWNORMAL) show_cmd = SW_SHOWMAXIMIZED;
    ShowWindow(hwnd_, show_cmd);
    UpdateWindow(hwnd_);
    t_window_shown_ = ms_since_start();
    log::info("window shown at {:.1f} ms", t_window_shown_);

    // Defer the playback engine until the first frame of UI is on screen.
    PostMessageW(hwnd_, WM_APP_START_ENGINE, 0, 0);
    if (settings_.always_on_top) set_always_on_top(true);
    return true;
}

void MainWindow::on_create() {
    apply_dark_title_bar();
    video_ = CreateWindowExW(0, kVideoClass, nullptr, WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS, 0, 0, 1, 1, hwnd_,
                             nullptr, GetModuleHandleW(nullptr), nullptr);
    // WS_DISABLED: Windows skips disabled windows (and their children, i.e. mpv's) in hit testing,
    // so every mouse message reaches this window.
}

void MainWindow::init_graphics() {
    // Device creation (D3D11 driver load, DirectComposition, fonts) costs ~250 ms on this class of
    // machine, so it runs on a helper thread while the window is already visible and mpv decodes.
    gfx_pending_ = std::make_unique<ui::Graphics>();
    gfx_thread_ = std::thread([this, g = gfx_pending_.get(), hwnd = hwnd_] {
        const bool ok = g->prepare(paths::exe_dir() / L"fonts");
        PostMessageW(hwnd, WM_APP_GFX_READY, ok ? 1 : 0, 0);
    });
}

void MainWindow::on_graphics_ready(bool ok) {
    if (gfx_thread_.joinable()) gfx_thread_.join();
    if (!ok || !gfx_pending_->attach(hwnd_)) {
        log::error("graphics init failed");
        gfx_pending_.reset();
        return;
    }
    gfx_ = std::move(gfx_pending_);
    t_gfx_ready_ = ms_since_start();
    overlay_ = std::make_unique<ui::Overlay>(*gfx_);
    overlay_->set_reduce_motion(reduce_motion());
    sections_ = std::make_unique<ui::SectionsView>(*gfx_);
    sections_->set_reduce_motion(reduce_motion());
    if (!tasks_) tasks_ = std::make_unique<TaskQueue>();
    thumbs_ = std::make_unique<TaskQueue>();
    on_size();
    push_model();
    update_timers();
    if (image_mode_) show_image_view();
    init_shell_integration();
    if (pending_osd_) {
        auto [t, c] = std::move(*pending_osd_);
        pending_osd_.reset();
        osd(t, c);
    }
}

void MainWindow::apply_dark_title_bar() {
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    COLORREF caption = ui::tokens::color::bg_colorref;
    DwmSetWindowAttribute(hwnd_, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
    COLORREF text = RGB(0xA3, 0x9E, 0x97);  // tokens::color::text_muted
    DwmSetWindowAttribute(hwnd_, 36 /*DWMWA_TEXT_COLOR*/, &text, sizeof(text));
}

void MainWindow::start_engine() {
    if (engine_started_) return;
    engine_started_ = true;
    core::PlayerOptions po;
    po.hwdec = settings_.hwdec;
    po.volume = settings_.remember_volume ? settings_.volume : 100.0;
    po.fonts_dir = paths::exe_dir() / L"fonts";
    po.cache_dir = paths::cache_dir() / L"shaders";
    char vo_env[64]{};
    if (GetEnvironmentVariableA("DVEXO_VO", vo_env, sizeof(vo_env)) > 0) po.vo = vo_env;  // perf experiments
    po.sub_font = settings_.sub_font;
    auto st = player_.create(video_, po, [this] {
        // mpv thread: coalesce wakeups into one posted message.
        if (!mpv_wakeup_pending_.exchange(true)) PostMessageW(hwnd_, WM_APP_MPV, 0, 0);
    });
    if (!launch_.perf_report.empty()) settings_.resume_playback = false;  // comparable benchmark runs
    if (!st) {
        log::error("player init failed: {}", st.error());
        MessageBoxW(hwnd_, widen("The playback engine could not start: " + st.error()).c_str(), L"DVEXO Player",
                    MB_ICONERROR);
        return;
    }
    if (!settings_.sub_auto_load) player_.set_string("sub-auto", "no");
    player_.set_string("sub-font-size", std::to_string(settings_.sub_size).c_str());
    if (settings_.remember_speed) player_.set_speed(settings_.speed);
    t_engine_ready_ = ms_since_start();
    log::info("engine ready at {:.1f} ms", t_engine_ready_);
}

void MainWindow::on_size() {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (video_) MoveWindow(video_, 0, 0, rc.right, rc.bottom, TRUE);
    if (overlay_) overlay_->resize(dip(rc.right), dip(rc.bottom));
    if (sections_) sections_->resize(dip(rc.right), dip(rc.bottom));
    if (overlay_ && sections_) overlay_->set_title_limit(sections_->nav_left());
    dupes_request_thumbs();
    if (image_view_) {
        image_view_->resize(dip(rc.right), dip(rc.bottom));
        if (image_mode_) after_image_view_change();
    }
}

void MainWindow::on_mpv_events() {
    mpv_wakeup_pending_ = false;
    const uint32_t ch = player_.process_events();
    if (ch == core::kChangedNone) return;
    const auto& s = player_.state();
    if (ch & core::kChangedVolume) volume_seen_ = true;
    if (ch & core::kChangedFile) {
        const bool show_video = s.loaded && (s.has_video || s.is_image);
        ShowWindow(video_, show_video ? SW_SHOWNA : SW_HIDE);
    }
    if (ch & core::kChangedFirstFrame) {
        on_file_loaded();
        if (gfx_deferred_) {
            gfx_deferred_ = false;
            init_graphics();
        }
        if (t_first_frame_ == 0) {
            t_first_frame_ = ms_since_start();
            log::info("first frame at {:.1f} ms (open called at {:.1f})", t_first_frame_, t_open_called_);
            if (launch_.perf_full) perf_on_first_frame();
            else if (!launch_.perf_report.empty()) SetTimer(hwnd_, kTimerPerfExit, launch_.perf_exit ? 1500 : 10, nullptr);
        }
    }
    if ((ch & core::kChangedRestart) && launch_.perf_full) perf_on_restart();
    if (on_page() && (ch & (core::kChangedFile | core::kChangedFirstFrame))) {
        if (sections_->section() == ui::Section::Audio) refresh_audio_meta();
        if (sections_->section() == ui::Section::Ocr) push_ocr_page();
    }
    // mpv "plays" an undecodable picture as a black screen: no video size means nothing was decoded.
    if (image_fallback_ && (ch & core::kChangedFirstFrame) && player_.get_string("video-params/w").empty()) {
        const auto* cur = playlist_.current();
        if (cur) show_image_error(*cur);
        player_.stop();
    }
    if ((ch & core::kChangedEnded) && gfx_deferred_) {  // the first file failed: still show the UI
        gfx_deferred_ = false;
        init_graphics();
    }
    if (ch & core::kChangedEnded) on_playback_ended();
    update_shell_integration(ch);
    if (ch & core::kChangedPause) update_timers();
    if (ch & (core::kChangedPause | core::kChangedFile | core::kChangedVolume | core::kChangedSpeed |
              core::kChangedTracks | core::kChangedChapters | core::kChangedLoop | core::kChangedSeek))
        push_model();
}

void MainWindow::push_model() {
    if (!overlay_) return;
    const auto& s = player_.state();
    ui::ViewModel vm;
    if (image_mode_) {
        fill_image_model(vm);
        show_model(vm);
        return;
    }
    vm.has_media = s.loaded || (!s.idle && !s.path.empty());
    vm.title = widen(s.title.empty() ? narrow(s.path.filename().wstring()) : s.title);
    vm.time = s.time_pos;
    vm.duration = s.duration;
    vm.cache_end = s.cache_end;
    vm.paused = s.paused;
    vm.volume = s.volume;
    vm.mute = s.mute;
    vm.speed = s.speed;
    vm.fullscreen = fullscreen_;
    vm.always_on_top = settings_.always_on_top;
    vm.is_image = false;  // picture controls belong to the image viewer; mpv only shows formats Windows can't
    vm.is_audio_only = s.loaded && !s.has_video;
    vm.show_remaining = settings_.show_remaining_time;
    int audio = 0;
    for (const auto& t : s.tracks) {
        if (t.type == core::TrackType::Sub) vm.has_subs = true;
        if (t.type == core::TrackType::Audio) ++audio;
    }
    vm.has_multiple_audio = audio > 1;
    vm.has_playlist = playlist_.size() > 1;
    vm.ab_a = s.ab_a;
    vm.ab_b = s.ab_b;
    vm.mark_in = mark_in_;
    vm.mark_out = mark_out_;
    for (const auto& c : s.chapters) vm.chapter_marks.push_back(c.time);
    vm.bookmark_marks = bookmarks_;
    show_model(vm);
}

void MainWindow::show_model(const ui::ViewModel& vm) {
    if (sections_) overlay_->set_title_limit(sections_->nav_left());
    overlay_->set_model(vm);
    push_audio_page();

    std::wstring title = vm.has_media ? vm.title + L" \u2014 DVEXO Player" : L"DVEXO Player";
    wchar_t cur[512];
    GetWindowTextW(hwnd_, cur, 512);
    if (title != cur) SetWindowTextW(hwnd_, title.c_str());
}

void MainWindow::update_timers() {
    const auto& s = player_.state();
    const bool playing = s.loaded && !s.paused && !image_mode_;
    // Time readout refresh only while the chrome is visible and media is playing.
    const bool audio_page = sections_ && sections_->section() == ui::Section::Audio;
    if (playing && overlay_ && ((overlay_->chrome_visible() && !on_page()) || audio_page))
        SetTimer(hwnd_, kTimerUi, 250, nullptr);
    else KillTimer(hwnd_, kTimerUi);
    if (playing) SetTimer(hwnd_, kTimerResume, 15000, nullptr);
    else KillTimer(hwnd_, kTimerResume);
    // Paused: keep the chrome up. Playing (or a picture in fullscreen): hide after idle.
    if (playing || (image_mode_ && fullscreen_)) SetTimer(hwnd_, kTimerIdle, ui::tokens::motion::idle_hide_ms, nullptr);
    else {
        KillTimer(hwnd_, kTimerIdle);
        if (overlay_) overlay_->show_chrome(true);
        sync_nav_chrome(true);
    }
}

void MainWindow::poke_chrome() {
    if (!overlay_) return;
    if (cursor_hidden_) {
        cursor_hidden_ = false;
        ShowCursor(TRUE);
    }
    if (!overlay_->chrome_visible()) {
        overlay_->show_chrome(true);
        sync_nav_chrome(true);
        push_model();
    }
    update_timers();
}

void MainWindow::on_timer(UINT_PTR id) {
    switch (id) {
    case kTimerUi: push_model(); break;
    case kTimerIdle: {
        KillTimer(hwnd_, kTimerIdle);
        const auto& s = player_.state();
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd_, &pt);
        const bool over_chrome = overlay_ && (overlay_->hit_chrome(dip(pt.x), dip(pt.y)) ||
                                              (sections_ && sections_->hit_test(dip(pt.x), dip(pt.y))));
        if (on_page()) break;  // pages keep the cursor; the player chrome is underneath anyway
        const bool may_hide = image_mode_ ? fullscreen_ : s.loaded && !s.paused;
        if (may_hide && !over_chrome && !overlay_->menu_open() && !overlay_->is_dragging()) {
            overlay_->show_chrome(false);
            sync_nav_chrome(false);
            KillTimer(hwnd_, kTimerUi);
            RECT rc;
            GetClientRect(hwnd_, &rc);
            if (PtInRect(&rc, pt) && GetForegroundWindow() == hwnd_ && !cursor_hidden_) {
                cursor_hidden_ = true;
                ShowCursor(FALSE);
            }
        } else if (may_hide) {
            SetTimer(hwnd_, kTimerIdle, ui::tokens::motion::idle_hide_ms, nullptr);
        }
        break;
    }
    case kTimerOsd:
        if (!overlay_ || !overlay_->tick(now_ms())) KillTimer(hwnd_, kTimerOsd);
        break;
    case kTimerResume: save_resume(); break;
    case 7 /*kTimerAnim*/: on_image_animation_tick(); break;
    case 6 /*kTimerPerfStep*/:
        KillTimer(hwnd_, 6);
        perf_step();
        break;
    case kTimerPerfExit:
        KillTimer(hwnd_, kTimerPerfExit);
        write_perf_report();
        if (launch_.perf_exit) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        break;
    }
}

void MainWindow::write_perf_report() {
    if (launch_.perf_report.empty() || perf_written_) return;
    perf_written_ = true;
    PROCESS_MEMORY_COUNTERS_EX2 pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
    std::ofstream out(launch_.perf_report, std::ios::trunc);
    out << "{\n"
        << "  \"main_entry_ms\": " << t_main_ << ",\n"
        << "  \"gfx_ready_ms\": " << t_gfx_ready_ << ",\n"
        << "  \"window_shown_ms\": " << t_window_shown_ << ",\n"
        << "  \"engine_ready_ms\": " << t_engine_ready_ << ",\n"
        << "  \"open_called_ms\": " << t_open_called_ << ",\n"
        << "  \"first_frame_ms\": " << t_first_frame_ << ",\n"
        << "  \"working_set_mb\": " << pmc.WorkingSetSize / 1048576.0 << ",\n"
        << "  \"private_mb\": " << pmc.PrivateUsage / 1048576.0 << ",\n"
        << "  \"private_working_set_mb\": " << pmc.PrivateWorkingSetSize / 1048576.0 << ",\n"
        << "  \"playback_cpu_percent\": " << perf_cpu_percent_ << ",\n"
        << "  \"playback_private_working_set_mb\": " << perf_play_pws_mb_ << ",\n"
        << "  \"playback_private_mb\": " << perf_play_private_mb_ << ",\n"
        << "  \"seek_ms\": [";
    for (size_t i = 0; i < perf_seek_ms_.size(); ++i) out << (i ? ", " : "") << perf_seek_ms_[i];
    out << "],\n"
        << "  \"hwdec\": \"" << player_.state().hwdec_current << "\"\n"
        << "}\n";
}

void MainWindow::on_key(WPARAM vk, bool down) {
    if (!down) return;
    core::KeyChord c{static_cast<uint16_t>(vk), (GetKeyState(VK_CONTROL) & 0x8000) != 0,
                     (GetKeyState(VK_SHIFT) & 0x8000) != 0, (GetKeyState(VK_MENU) & 0x8000) != 0};
    if (overlay_ && overlay_->selecting()) {
        on_ui_event(overlay_->region_key(static_cast<unsigned>(vk)));
        return;
    }
    if (overlay_ && overlay_->menu_open() && vk == VK_ESCAPE) {
        overlay_->close_menu();
        return;
    }
    // Ctrl+1..4: sections.
    if (c.ctrl && !c.alt && !c.shift && vk >= '1' && vk <= '4' && sections_ && !mini_) {
        switch_section(static_cast<ui::Section>(vk - '1'));
        return;
    }
    if (on_page_key(vk, c.ctrl) || on_image_key(vk, c.ctrl || c.alt)) return;
    const core::Action a = shortcuts_.lookup(c);
    if (a != core::Action::None) execute(a);
    else if (vk == VK_HOME && player_.state().loaded) player_.seek_absolute(0, false);  // "start over"
    else if (vk == VK_END && player_.state().loaded && player_.state().duration > 5)
        player_.seek_absolute(player_.state().duration - 5, false);
}

void MainWindow::on_mouse_move(float x, float y) {
    if (!mouse_tracking_) {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        mouse_tracking_ = true;
    }
    if (on_page()) {
        on_section_event(sections_->pointer_move(x, y));
        return;
    }
    POINT p{static_cast<LONG>(x), static_cast<LONG>(y)};
    if (p.x != last_mouse_.x || p.y != last_mouse_.y) {  // ignore synthetic moves (e.g. ShowCursor)
        last_mouse_ = p;
        poke_chrome();
    }
    if (on_image_mouse(WM_MOUSEMOVE, x, y)) return;  // panning a picture
    if (sections_) sections_->pointer_move(x, y);  // nav hover
    if (overlay_) on_ui_event(overlay_->pointer_move(x, y));
}

void MainWindow::on_mouse_button(UINT msg, float x, float y) {
    if (!overlay_) return;
    if (on_page()) {
        if (overlay_->menu_open() && msg == WM_LBUTTONDOWN) {  // popovers (speed menu) sit above pages
            on_ui_event(overlay_->pointer_down(x, y));
            return;
        }
        if (overlay_->menu_open() && msg == WM_LBUTTONUP) {
            on_ui_event(overlay_->pointer_up(x, y));
            return;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
            SetCapture(hwnd_);
            on_section_event(sections_->pointer_down(x, y));
        } else if (msg == WM_LBUTTONUP) {
            ReleaseCapture();
            on_section_event(sections_->pointer_up(x, y));
        }
        return;
    }
    // Player section: a press on the nav belongs to the nav.
    if ((msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) && sections_ && sections_->hit_test(x, y) &&
        !overlay_->menu_open()) {
        nav_pressed_ = true;
        SetCapture(hwnd_);
        sections_->pointer_down(x, y);
        return;
    }
    if (msg == WM_LBUTTONUP && nav_pressed_) {
        nav_pressed_ = false;
        ReleaseCapture();
        on_section_event(sections_->pointer_up(x, y));
        return;
    }
    poke_chrome();
    if (msg == WM_LBUTTONDBLCLK && (overlay_->hit_chrome(x, y) || overlay_->menu_open()))
        msg = WM_LBUTTONDOWN;  // fast clicks on a button are separate clicks
    if (on_image_mouse(msg, x, y)) return;
    switch (msg) {
    case WM_LBUTTONDOWN:
        SetCapture(hwnd_);
        on_ui_event(overlay_->pointer_down(x, y));
        break;
    case WM_LBUTTONUP:
        ReleaseCapture();
        on_ui_event(overlay_->pointer_up(x, y));
        break;
    case WM_LBUTTONDBLCLK: {
        if (!player_.state().loaded) break;
        RECT rc;
        GetClientRect(hwnd_, &rc);
        const float w = dip(rc.right);
        if (settings_.double_click_seek_zones && x < w / 3) execute(core::Action::SeekBackLarge);
        else if (settings_.double_click_seek_zones && x > w * 2 / 3) execute(core::Action::SeekForwardLarge);
        else execute(core::Action::Fullscreen);
        break;
    }
    case WM_RBUTTONUP: open_menu_for(ui::ButtonId::More, {x, y, 0, 0}); break;
    case WM_MBUTTONUP: execute(core::Action::PlayPause); break;
    }
}

void MainWindow::on_wheel(float x, float y, float delta) {
    if (overlay_ && overlay_->menu_wheel(delta)) return;
    if (on_page()) {
        sections_->wheel(x, y, delta);
        dupes_request_thumbs();
        return;
    }
    poke_chrome();
    if (!overlay_) return;
    if (image_mode_) {
        if (image_view_) image_view_->zoom_step(delta > 0 ? 1 : -1, x, y);
        after_image_view_change();
        return;
    }
    auto ev = overlay_->wheel_over_volume(x, y, delta);
    if (ev.kind != ui::UiEvent::Kind::None) {
        on_ui_event(ev);
        return;
    }
    if (settings_.wheel == core::WheelAction::Seek) execute(delta > 0 ? core::Action::SeekForward : core::Action::SeekBack);
    else execute(delta > 0 ? core::Action::VolumeUp : core::Action::VolumeDown);
}

void MainWindow::on_ui_event(const ui::UiEvent& ev) {
    using K = ui::UiEvent::Kind;
    switch (ev.kind) {
    case K::None: break;
    case K::Button:
        switch (ev.button) {
        case ui::ButtonId::PlayPause: execute(core::Action::PlayPause); break;
        case ui::ButtonId::Prev: execute(core::Action::Previous); break;
        case ui::ButtonId::Next: execute(core::Action::Next); break;
        case ui::ButtonId::Mute: execute(core::Action::Mute); break;
        case ui::ButtonId::Fullscreen: execute(core::Action::Fullscreen); break;
        case ui::ButtonId::Pin: execute(core::Action::AlwaysOnTop); break;
        case ui::ButtonId::Capture: execute(core::Action::CaptureText); break;
        case ui::ButtonId::Info: execute(core::Action::MediaInfo); break;
        case ui::ButtonId::ZoomIn: on_image_key(VK_OEM_PLUS, false); break;
        case ui::ButtonId::ZoomOut: on_image_key(VK_OEM_MINUS, false); break;
        case ui::ButtonId::Fit: on_image_key('0', false); break;
        case ui::ButtonId::Rotate: on_image_key('R', false); break;
        default: open_menu_for(ev.button, ev.anchor); break;
        }
        break;
    case K::SeekTo:
        // Fast keyframe seeks while dragging, one exact seek on release.
        player_.seek_absolute(ev.value, ev.final);
        if (!ev.final) preview_hover(ev.value);
        break;
    case K::SeekPreview: preview_hover(ev.value); break;
    case K::SeekPreviewEnd: preview_end(); break;
    case K::Volume:
        if (player_.state().mute) player_.set_mute(false);
        player_.set_volume(ev.value);
        break;
    case K::MenuPick: on_menu_pick(ev.menu_id, ev.tag); break;
    case K::MenuDismiss: break;
    case K::RegionSelected: on_region_selected(ev.anchor); break;
    case K::RegionCancelled:
        capture_frame_.reset();
        if (capture_resume_) player_.set_pause(false);
        capture_resume_ = false;
        break;
    }
}

void MainWindow::set_fullscreen(bool on) {
    if (on == fullscreen_) return;
    if (mini_) set_mini_player(false);
    fullscreen_ = on;
    if (on) {
        saved_placement_.length = sizeof(saved_placement_);
        GetWindowPlacement(hwnd_, &saved_placement_);
        saved_style_ = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, (saved_style_ & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        const RECT& m = mi.rcMonitor;
        SetWindowPos(hwnd_, nullptr, m.left, m.top, m.right - m.left, m.bottom - m.top,
                     SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongPtrW(hwnd_, GWL_STYLE, saved_style_);
        SetWindowPlacement(hwnd_, &saved_placement_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    }
    if (sections_) sections_->set_nav_enabled(on_page() || (!fullscreen_ && !mini_));  // pages keep it in full screen
    push_model();
}

void MainWindow::set_always_on_top(bool on) {
    settings_.always_on_top = on;
    SetWindowPos(hwnd_, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    push_model();
}

void MainWindow::set_mini_player(bool on) {
    if (on == mini_) return;
    if (on && on_page()) switch_section(ui::Section::Player);
    if (fullscreen_) set_fullscreen(false);
    mini_ = on;
    if (on) {
        saved_placement_.length = sizeof(saved_placement_);
        GetWindowPlacement(hwnd_, &saved_placement_);
        saved_style_ = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        // Small borderless, resizable, always-on-top window in the bottom-right of the work area.
        const UINT dpi = GetDpiForWindow(hwnd_);
        const auto& s = player_.state();
        const double aspect = s.video_aspect > 0 ? s.video_aspect : 16.0 / 9.0;
        const int w = MulDiv(400, dpi, 96), h = static_cast<int>(w / aspect);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        const int margin = MulDiv(24, dpi, 96);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN | WS_VISIBLE);
        SetWindowPos(hwnd_, HWND_TOPMOST, mi.rcWork.right - w - margin, mi.rcWork.bottom - h - margin, w, h,
                     SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(hwnd_, GWL_STYLE, saved_style_);
        SetWindowPlacement(hwnd_, &saved_placement_);
        SetWindowPos(hwnd_, settings_.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
    }
    if (sections_) sections_->set_nav_enabled(!fullscreen_ && !mini_);
    push_model();
}

LRESULT CALLBACK MainWindow::wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(h, msg, wp, lp);
    // Everything the UI thread does starts here, so this is where an unexpected error is contained.
    const int64_t t0 = now_ms();
    try {
        const LRESULT r = self->handle(msg, wp, lp);
        // Evidence for a freeze report: which message blocked the window, and for how long.
        if (const int64_t ms = now_ms() - t0; ms > 100 && msg != WM_CLOSE && msg != WM_DESTROY)
            log::warn("slow message 0x{:04X} ({}): {} ms", msg, wp, ms);
        return r;
    } catch (const std::exception& e) {
        self->report_error(e.what());
    } catch (...) {
        self->report_error("unknown exception");
    }
    return 0;
}

void MainWindow::report_error(const char* what) noexcept {
    try {
        log::error("unexpected error: {}", what);
        if (now_ms() - last_error_ms_ < 3000) return;  // one message, not a stream of them
        last_error_ms_ = now_ms();
        osd(L"Something went wrong", L"DVEXO is still running. Details are in the log.");
    } catch (...) {  // nothing more can be done, e.g. out of memory
    }
}

LRESULT MainWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    if (smtc_ && smtc_->handle_message(msg, wp, lp)) return 0;
    if (taskbar_ && msg == platform::Taskbar::button_created_message()) {
        taskbar_->on_button_created();
        return 0;
    }
    const float mx = dip(GET_X_LPARAM(lp)), my = dip(GET_Y_LPARAM(lp));
    switch (msg) {
    case WM_CREATE: on_create(); return 0;
    case WM_APP_START_ENGINE: {
        // With a file to play, let mpv have the GPU driver to itself until the first frame is up;
        // the overlay is prepared right after (it is hidden during playback start anyway).
        // (measured: ~40 ms faster first frame). A picture needs the graphics, not the engine.
        startup_done_ = true;
        const auto files = pending_open_.empty() ? launch_.files : pending_open_;
        pending_open_.clear();
        const bool image = !files.empty() && is_image_file(files.front());
        gfx_deferred_ = !files.empty() && !image;
        if (!gfx_deferred_) init_graphics();
        if (!image) start_engine();
        if (gfx_deferred_ && !player_.valid()) {
            gfx_deferred_ = false;
            init_graphics();
        }
        if (!files.empty()) open_files(files);
        else if (launch_.perf_exit) SetTimer(hwnd_, kTimerPerfExit, 3000, nullptr);  // idle memory after 3 s
        return 0;
    }
    case WM_APP_GFX_READY: on_graphics_ready(wp != 0); return 0;
    case WM_APP_OCR_DONE: on_ocr_done(lp); return 0;
    case WM_APP + 5: on_clip_done(lp); return 0;
    case WM_APP_WORKER_EVENT: on_worker_event(reinterpret_cast<worker::WorkerEvent*>(lp)); return 0;
    case WM_APP_WORKER_SENT: on_worker_sent(lp); return 0;
    case WM_APP_IMAGE_READY: on_image_ready(lp); return 0;
    case WM_APP_OCR_LANGS: on_ocr_langs(lp); return 0;
    case WM_APP_VIEWER_IMAGE: on_viewer_image(lp); return 0;
    case WM_APP_PREVIEW_IMAGE: on_preview_image(lp); return 0;
    case WM_APP_CACHE_SIZE: on_cache_size(wp); return 0;
    case WM_CHAR:
        if (sections_ && sections_->section() == ui::Section::Settings) on_settings_char(static_cast<wchar_t>(wp));
        return 0;
    case WM_APP + 50:  // automation hook (tests/integration): wParam = core::Action
        if (wp > 0 && wp < static_cast<WPARAM>(core::Action::kCount)) execute(static_cast<core::Action>(wp));
        return 0;
    case WM_APP_MPV: on_mpv_events(); return 0;
    case WM_SIZE: on_size(); return 0;
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        if (gfx_) gfx_->set_dpi(static_cast<float>(HIWORD(wp)));
        SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        on_size();
        push_model();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        const UINT dpi = GetDpiForWindow(hwnd_);
        mmi->ptMinTrackSize = {MulDiv(mini_ ? 240 : 480, dpi, 96), MulDiv(mini_ ? 135 : 270, dpi, 96)};
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (msg == WM_SYSKEYDOWN && wp != VK_RETURN && wp != VK_F4) break;  // keep Alt+Space etc.
        poke_chrome();
        on_key(wp, true);
        return 0;
    case WM_APPCOMMAND:
        if (auto b = platform::media_button_from_appcommand(lp)) {
            on_media_button(*b);
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: on_mouse_move(mx, my); return 0;
    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lp) != hwnd_) image_drag_ = false;  // e.g. Alt+Tab while panning
        return 0;
    case WM_MOUSELEAVE:
        mouse_tracking_ = false;
        if (overlay_) overlay_->pointer_leave();
        if (sections_) sections_->pointer_leave();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: on_mouse_button(msg, mx, my); return 0;
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd_, &p);
        on_wheel(dip(p.x), dip(p.y), static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)));
        return 0;
    }
    case WM_NCHITTEST: {
        // Mini player: drag anywhere that is not chrome.
        LRESULT hit = DefWindowProcW(hwnd_, msg, wp, lp);
        if (mini_ && hit == HTCLIENT) {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd_, &p);
            if (!overlay_ || !overlay_->hit_chrome(dip(p.x), dip(p.y))) return HTCAPTION;
        }
        return hit;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && cursor_hidden_) {
            SetCursor(nullptr);
            return TRUE;
        }
        if (LOWORD(lp) == HTCLIENT && sections_ && sections_->hover_clickable()) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_TIMER: on_timer(wp); return 0;
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        std::vector<std::filesystem::path> files;
        const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; ++i) {
            const UINT len = DragQueryFileW(drop, i, nullptr, 0);
            std::wstring f(len, L'\0');
            DragQueryFileW(drop, i, f.data(), len + 1);
            files.emplace_back(std::move(f));
        }
        DragFinish(drop);
        open_files(files);
        SetForegroundWindow(hwnd_);
        return 0;
    }
    case WM_COPYDATA:
        if (auto args = platform::decode_copydata(reinterpret_cast<const COPYDATASTRUCT*>(lp))) {
            platform::bring_to_front(hwnd_);
            std::vector<std::filesystem::path> files(args->begin(), args->end());
            if (!files.empty()) open_files(files);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (auto tb = platform::Taskbar::thumb_button_from_command(wp)) {
            on_media_button(*tb == platform::ThumbButton::Previous ? platform::MediaButton::Previous
                            : *tb == platform::ThumbButton::Next   ? platform::MediaButton::Next
                                                                   : platform::MediaButton::PlayPause);
            return 0;
        }
        break;
    case WM_ACTIVATEAPP:
        if (!wp && cursor_hidden_) {
            cursor_hidden_ = false;
            ShowCursor(TRUE);
        }
        break;
    case WM_CLOSE:
        if (smtc_) smtc_->clear();
        save_resume();
        save_settings();
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        player_.destroy();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace dvexo::app
