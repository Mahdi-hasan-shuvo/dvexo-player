// Section navigation and the three section pages:
//   Duplicates    scan folders through worker.exe, review groups, recycle with confirmation
//   Text capture  OCR of the current frame or an image file, region selection, copy
//   Audio & Mini  now-playing view with transport, queue and the mini player switch
// All heavy work runs off the UI thread: worker IPC and image decodes on tasks_, OCR on
// ocr_thread_. Results come back as posted messages.
#include "app/main_window.h"

#include "common/log.h"
#include "common/strings.h"
#include "imageview/wic_decoder.h"
#include "ocr/ocr_service.h"
#include "platform/file_types.h"
#include "platform/shell.h"
#include "worker/worker_client.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

#include <shobjidl.h>

namespace dvexo::app {
namespace {

constexpr UINT WM_APP_WORKER_EVENT = WM_APP + 6;
constexpr UINT WM_APP_IMAGE_READY = WM_APP + 7;
constexpr UINT WM_APP_WORKER_SENT = WM_APP + 8;
constexpr UINT WM_APP_OCR_LANGS = WM_APP + 9;
constexpr int64_t kOcrImageKey = 1, kArtKey = 2;
constexpr int64_t kFirstThumbKey = 1ll << 32;
constexpr int kThumbEdge = 480;
constexpr size_t kMaxThumbs = 96;     // in memory: about 50 MB
constexpr size_t kThumbsAtOnce = 4;  // being decoded

enum class ReqKind { Scan, Action, Preview, Other, SeekPreview };

struct SentInfo {
    int64_t id = -1;  // -1: send failed
    ReqKind kind = ReqKind::Other;
    int64_t key = 0;
    std::string error;
};

struct ImageReady {
    enum class Purpose { Thumb, OcrPage } purpose = Purpose::Thumb;
    int64_t key = 0;
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;
    std::wstring source;
    std::wstring error;
};

// Requests sent but whose id the UI thread has not learned yet (events can overtake the
// WM_APP_WORKER_SENT message): kept here until the id is registered.
std::map<int64_t, ReqKind> g_req_kind;
std::map<int64_t, int64_t> g_req_key;
std::map<int64_t, std::vector<std::unique_ptr<worker::WorkerEvent>>> g_orphans;

std::wstring human_size(uint64_t b) {
    const double v = static_cast<double>(b);
    if (v >= 1e9) return std::format(L"{:.2f} GB", v / 1e9);
    if (v >= 1e6) return std::format(L"{:.0f} MB", v / 1e6);
    if (v >= 1e3) return std::format(L"{:.0f} KB", v / 1e3);
    return std::format(L"{} B", b);
}

std::wstring human_count(uint64_t n) {
    std::wstring s = std::to_wstring(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), L",");
    return s;
}

std::wstring phase_label(const std::string& p) {
    if (p == "enumerate") return L"Finding files";
    if (p == "quick_hash") return L"Comparing file starts and ends";
    if (p == "full_hash") return L"Confirming identical files";
    if (p == "perceptual") return L"Comparing pictures and video frames";
    if (p == "grouping") return L"Grouping results";
    if (p == "done") return L"Finishing";
    return widen(p);
}

// Decodes a small version on the thumbnail queue; always answers (w == 0: it could not be decoded).
void decode_thumb(TaskQueue& queue, HWND hwnd, const std::filesystem::path& file, int64_t key) {
    queue.post([file, key, hwnd] {
        auto r = std::make_unique<ImageReady>(ImageReady{ImageReady::Purpose::Thumb, key});
        try {
            if (auto img = imageview::decode(file, kThumbEdge)) {
                r->w = img->width;
                r->h = img->height;
                r->bgra = std::move(img->bgra);
            }
        } catch (const std::exception& e) {  // e.g. out of memory on a gigantic picture
            log::warn("thumbnail failed: {}", e.what());
        }
        if (PostMessageW(hwnd, WM_APP_IMAGE_READY, 0, reinterpret_cast<LPARAM>(r.get()))) r.release();
    });
}

std::vector<std::filesystem::path> pick_folders(HWND owner) {
    std::vector<std::filesystem::path> out;
    wil::com_ptr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.put()))))
        return out;
    FILEOPENDIALOGOPTIONS o{};
    dlg->GetOptions(&o);
    dlg->SetOptions(o | FOS_PICKFOLDERS | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Choose folders to scan for duplicates");
    dlg->SetOkButtonLabel(L"Scan");
    if (const HRESULT hr = dlg->Show(owner); FAILED(hr)) {
        if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) log::warn("folder dialog failed: 0x{:08X}", static_cast<uint32_t>(hr));
        return out;
    }
    wil::com_ptr<IShellItemArray> items;
    if (const HRESULT hr = dlg->GetResults(items.put()); FAILED(hr)) {
        log::warn("folder dialog results: 0x{:08X}", static_cast<uint32_t>(hr));
        return out;
    }
    DWORD n = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n; ++i) {
        wil::com_ptr<IShellItem> it;
        if (FAILED(items->GetItemAt(i, it.put()))) continue;
        wil::unique_cotaskmem_string p;
        if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) out.emplace_back(p.get());
    }
    return out;
}

std::optional<std::filesystem::path> pick_image(HWND owner) {
    wil::com_ptr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dlg.put()))))
        return std::nullopt;
    std::wstring spec;
    for (auto e : platform::extensions(platform::MediaFamily::Image))
        spec += std::wstring(spec.empty() ? L"" : L";") + L"*." + std::wstring(e);
    const COMDLG_FILTERSPEC filters[] = {{L"Images", spec.c_str()}, {L"All files", L"*.*"}};
    dlg->SetFileTypes(2, filters);
    dlg->SetTitle(L"Open an image to read its text");
    if (FAILED(dlg->Show(owner))) return std::nullopt;
    wil::com_ptr<IShellItem> it;
    if (FAILED(dlg->GetResult(it.put()))) return std::nullopt;
    wil::unique_cotaskmem_string p;
    if (FAILED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) return std::nullopt;
    return std::filesystem::path(p.get());
}

} // namespace

// ----- TaskQueue ---------------------------------------------------------------------------------

TaskQueue::TaskQueue() : thread_([this] { run(); }) {}

TaskQueue::~TaskQueue() {
    {
        std::lock_guard lk(mu_);
        stop_ = true;
        q_.clear();
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void TaskQueue::post(std::function<void()> fn) {
    {
        std::lock_guard lk(mu_);
        q_.push_back(std::move(fn));
    }
    cv_.notify_one();
}

void TaskQueue::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // WIC decodes; never touches UI objects
    for (;;) {
        std::function<void()> fn;
        {
            std::unique_lock lk(mu_);
            cv_.wait(lk, [&] { return stop_ || !q_.empty(); });
            if (stop_) break;
            fn = std::move(q_.front());
            q_.pop_front();
        }
        try {
            fn();
        } catch (const std::exception& e) {
            log::error("background task failed: {}", e.what());
        } catch (...) {
            log::error("background task failed");
        }
    }
    CoUninitialize();
}

// ----- navigation --------------------------------------------------------------------------------

void MainWindow::sync_nav_chrome(bool shown) {
    if (sections_) sections_->show_nav_in_player(shown);
}

void MainWindow::switch_section(ui::Section s) {
    if (!sections_ || s == sections_->section()) return;
    if (s != ui::Section::Player) {
        if (fullscreen_ && !on_page()) set_fullscreen(false);
        if (mini_) set_mini_player(false);
        if (overlay_) {
            overlay_->close_menu();
            if (overlay_->selecting()) on_ui_event(overlay_->region_key(VK_ESCAPE));
        }
        if (cursor_hidden_) {
            cursor_hidden_ = false;
            ShowCursor(TRUE);
        }
    }
    if (sections_->section() == ui::Section::Duplicates) {
        dupes_pause_scan(true);
        sections_->trim_images(kFirstThumbKey, 0);  // keeps only the cards that were on screen
    }
    sections_->set_section(s);
    sections_->set_nav_enabled(on_page() || (!fullscreen_ && !mini_));
    switch (s) {
    case ui::Section::Player: poke_chrome(); break;
    case ui::Section::Duplicates:
        dupes_pause_scan(false);
        push_dupes();
        break;
    case ui::Section::Ocr:
        if (!ocr_langs_requested_) {
            ocr_langs_requested_ = true;
            tasks_->post([hwnd = hwnd_] {
                auto langs = ocr::OcrService().available_languages();
                auto* text = new std::wstring(langs.empty() ? L"No Windows OCR languages are installed."
                                                            : L"Installed OCR languages: ");
                for (size_t i = 0; i < langs.size(); ++i) *text += (i ? L", " : L"") + langs[i];
                if (!PostMessageW(hwnd, WM_APP_OCR_LANGS, 0, reinterpret_cast<LPARAM>(text))) delete text;
            });
        }
        push_ocr_page();
        break;
    case ui::Section::Settings: settings_opened(); break;
    case ui::Section::Audio:
        refresh_audio_meta();
        push_audio_page();
        break;
    }
    update_timers();
}

bool MainWindow::on_page_key(WPARAM vk, bool ctrl) {
    if (!on_page()) return false;
    if (sections_->section() == ui::Section::Duplicates && dupes_vm_.confirm) {
        if (vk == VK_ESCAPE) {
            dupes_vm_.confirm.reset();
            pending_recycle_.clear();
            push_dupes();
        }
        return true;  // modal: swallow everything else (no accidental Enter)
    }
    if (sections_->section() == ui::Section::Settings && !ctrl) {
        if (vk == VK_ESCAPE && !settings_query_.empty()) {
            settings_query_.clear();
            push_settings();
            return true;
        }
        // Typing goes to the search field (WM_CHAR), not to single-key shortcuts.
        if (vk == VK_BACK || vk == VK_SPACE || (vk >= '0' && vk <= 'Z') || (vk >= VK_OEM_1 && vk <= VK_OEM_8) ||
            (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE))
            return true;
    }
    float dy = 0;
    switch (vk) {
    case VK_ESCAPE:
        if (fullscreen_) set_fullscreen(false);
        else switch_section(ui::Section::Player);
        return true;
    case VK_UP: dy = ctrl ? 0.0f : -48.0f; break;
    case VK_DOWN: dy = ctrl ? 0.0f : 48.0f; break;
    case VK_PRIOR: dy = -400; break;
    case VK_NEXT: dy = 400; break;
    case VK_HOME: dy = -1e6f; break;
    case VK_END: dy = 1e6f; break;
    default: break;
    }
    if (dy == 0 || !sections_->scroll_by(dy)) return false;
    dupes_request_thumbs();
    return true;
}

void MainWindow::on_section_event(const ui::SectionEvent& ev) {
    using K = ui::SectionEvent::Kind;
    namespace sid = ui::sid;
    if (ev.kind == K::None) return;
    if (ev.id >= sid::SetToggle && ev.id <= sid::SetSearchClear) {
        on_settings_event(ev);
        return;
    }
    if (ev.kind == K::RegionSelected) {
        if (!ocr_page_frame_) return;
        const auto& f = *ocr_page_frame_;
        ocr::RectI r{static_cast<int>(std::floor(ev.rect.x)), static_cast<int>(std::floor(ev.rect.y)),
                     static_cast<int>(std::ceil(ev.rect.w)), static_cast<int>(std::ceil(ev.rect.h))};
        r.x = std::clamp(r.x, 0, f.width - 1);
        r.y = std::clamp(r.y, 0, f.height - 1);
        r.w = std::clamp(r.w, 1, f.width - r.x);
        r.h = std::clamp(r.h, 1, f.height - r.y);
        ocr_page_region_ = r;
        ocr_page_run();
        return;
    }
    if (ev.kind == K::Drag) {
        const auto& s = player_.state();
        if (ev.id == sid::AudSeek && s.loaded && s.duration > 0) player_.seek_absolute(ev.value * s.duration, ev.final);
        else if (ev.id == sid::AudVolume) {
            if (s.mute) player_.set_mute(false);
            player_.set_volume(std::round(ev.value * 100.0));
        }
        push_audio_page();
        return;
    }
    switch (ev.id) {
    case sid::Nav: switch_section(static_cast<ui::Section>(ev.tag)); break;
    // Duplicates
    case sid::DupTabVideos:
    case sid::DupTabImages:
        dupes_vm_.tab = ev.id == sid::DupTabVideos ? 0 : 1;
        sections_->scroll_by(-1e6f);
        push_dupes();
        break;
    case sid::DupScan: dupes_choose_and_scan(); break;
    case sid::DupCancelScan:
        if (scan_req_ >= 0) worker_send("dupes.cancel", {{"job", scan_req_}});
        else cancel_pending_ = true;  // the scan id is not known yet: cancel as soon as it is
        dupes_vm_.phase = L"Cancelling\u2026";
        push_dupes();
        break;
    case sid::DupOpenFolder:
    case sid::DupSelect:
    case sid::DupRecycle:
    case sid::DupPlay: {
        const int vg = ui::group_of(ev.tag), vi = ui::item_of(ev.tag);
        if (vg < 0 || vg >= static_cast<int>(dup_view_map_.size())) break;
        const int g = dup_view_map_[static_cast<size_t>(vg)];
        auto& grp = dup_groups_[static_cast<size_t>(g)];
        if (vi < 0 || vi >= static_cast<int>(grp.items.size())) break;
        auto& f = grp.items[static_cast<size_t>(vi)];
        if (ev.id == sid::DupOpenFolder) {
            if (!platform::show_in_folder(f.path)) osd(L"Couldn't open the folder", f.path.parent_path().wstring());
        } else if (ev.id == sid::DupSelect) {
            if (dupes_vm_.busy) break;
            if (!toggle_selected(grp, vi)) osd(L"One copy must stay", L"Every group keeps at least one file");
            push_dupes();
        } else if (ev.id == sid::DupPlay) {
            switch_section(ui::Section::Player);
            open_files({f.path});
        } else {
            dupes_confirm_recycle({{g, vi}});
        }
        break;
    }
    case sid::DupRecycleGroup: {
        const int vg = static_cast<int>(ev.tag);
        if (vg < 0 || vg >= static_cast<int>(dup_view_map_.size())) break;
        const int g = dup_view_map_[static_cast<size_t>(vg)];
        const auto& grp = dup_groups_[static_cast<size_t>(g)];
        std::vector<std::pair<int, int>> items;
        for (int i = 0; i < static_cast<int>(grp.items.size()); ++i)
            if (i != grp.best && !grp.items[static_cast<size_t>(i)].removed) items.emplace_back(g, i);
        if (!items.empty()) dupes_confirm_recycle(std::move(items));
        break;
    }
    case sid::DupConfirmCancel:
        dupes_vm_.confirm.reset();
        pending_recycle_.clear();
        push_dupes();
        break;
    case sid::DupConfirm:
        dupes_vm_.confirm.reset();
        if (pending_recycle_.empty()) break;
        for (auto [g, i] : pending_recycle_)
            dup_groups_[static_cast<size_t>(g)].items[static_cast<size_t>(i)].queued = true;
        recycle_next_ = 0;
        recycle_ok_ = recycle_worker_errors_ = 0;
        recycle_failures_.clear();
        dupes_vm_.busy = true;
        dupes_recycle_next();
        break;
    case sid::DupStop:
        // The file being moved right now finishes; the rest stay where they are.
        if (!dupes_vm_.busy) break;
        for (size_t k = recycle_next_; k < pending_recycle_.size(); ++k) {
            const auto [g, i] = pending_recycle_[k];
            dup_groups_[static_cast<size_t>(g)].items[static_cast<size_t>(i)].queued = false;
        }
        pending_recycle_.resize(std::min(recycle_next_, pending_recycle_.size()));
        push_dupes();
        break;
    case sid::DupSelectAll: {
        if (dupes_vm_.busy) break;
        const bool video = dupes_vm_.tab == 0;
        set_all_selected(dup_groups_, video, !all_selected(dup_groups_, video));
        push_dupes();
        break;
    }
    case sid::DupDeleteSelected: {
        std::vector<std::pair<int, int>> items;
        for (size_t g = 0; g < dup_groups_.size(); ++g)
            for (size_t i = 0; i < dup_groups_[g].items.size(); ++i)
                if (dup_groups_[g].is_video() == (dupes_vm_.tab == 0) && dup_groups_[g].items[i].selected)
                    items.emplace_back(static_cast<int>(g), static_cast<int>(i));
        dupes_confirm_recycle(std::move(items));
        break;
    }
    case sid::DupDismissFailures:
        recycle_failures_.clear();
        push_dupes();
        break;
    // Text capture
    case sid::OcrCapture: ocr_page_capture(); break;
    case sid::OcrOpenImage: ocr_page_open_image(); break;
    case sid::OcrWhole:
        ocr_page_region_.reset();
        ocr_page_run();
        break;
    case sid::OcrCopy:
    case sid::OcrCopyLine: {
        std::wstring text;
        for (size_t i = 0; i < ocr_vm_.lines.size(); ++i) {
            if (i) text += ev.id == sid::OcrCopyLine ? L" " : L"\r\n";
            text += ocr_vm_.lines[i];
        }
        copy_text_to_clipboard(text);
        osd(L"Copied", ev.id == sid::OcrCopyLine ? L"Text as one line" : L"Text");
        break;
    }
    case sid::OcrLine:
        if (ev.tag >= 0 && ev.tag < static_cast<int64_t>(ocr_vm_.lines.size())) {
            copy_text_to_clipboard(ocr_vm_.lines[static_cast<size_t>(ev.tag)]);
            osd(L"Copied", L"One line");
        }
        break;
    // Audio & Mini
    case sid::AudPlay: execute(core::Action::PlayPause); break;
    case sid::AudPrev: execute(core::Action::Previous); break;
    case sid::AudNext: execute(core::Action::Next); break;
    case sid::AudMute: execute(core::Action::Mute); break;
    case sid::AudShuffle: execute(core::Action::ToggleShuffle); break;
    case sid::AudRepeat: execute(core::Action::CycleRepeat); break;
    case sid::AudOpen: open_dialog(false); break;
    case sid::AudQueue: play_index(static_cast<size_t>(ev.tag)); break;
    case sid::AudSpeed: open_menu_for(ui::ButtonId::Speed, ev.rect); break;
    case sid::AudMini:
        if (!player_.state().loaded) break;
        switch_section(ui::Section::Player);
        set_mini_player(true);
        break;
    default: break;
    }
    if (sections_->section() == ui::Section::Audio) push_audio_page();
}

// ----- worker IPC --------------------------------------------------------------------------------

void MainWindow::worker_send_kind(std::string type, nlohmann::json params, int kind, int64_t key) {
    if (!worker_) {
        worker::WorkerClient::Options o;
        o.on_event = [hwnd = hwnd_](const worker::WorkerEvent& ev) {
            auto* copy = new worker::WorkerEvent(ev);
            if (!PostMessageW(hwnd, WM_APP_WORKER_EVENT, 0, reinterpret_cast<LPARAM>(copy))) delete copy;
        };
        if (!launch_.data_root.empty()) {
            o.pipe_name = std::format(L"\\\\.\\pipe\\dvexo-worker-test-{}", GetCurrentProcessId());
            o.extra_args = {L"--data-root", L"\"" + launch_.data_root.wstring() + L"\""};
        }
        worker_ = std::make_shared<worker::WorkerClient>(std::move(o));
    }
    tasks_->post([w = worker_, type = std::move(type), params = std::move(params), kind, key, hwnd = hwnd_] {
        auto r = w->send(type, params);  // may spawn worker.exe and wait for its pipe
        auto* info = new SentInfo{r ? *r : -1, static_cast<ReqKind>(kind), key, r ? std::string() : r.error()};
        if (!PostMessageW(hwnd, WM_APP_WORKER_SENT, 0, reinterpret_cast<LPARAM>(info))) delete info;
    });
}

void MainWindow::worker_send(std::string type, nlohmann::json params, std::function<void(int64_t)>) {
    worker_send_kind(std::move(type), std::move(params), static_cast<int>(ReqKind::Other));
}

void MainWindow::on_worker_sent(LPARAM lp) {
    std::unique_ptr<SentInfo> info(reinterpret_cast<SentInfo*>(lp));
    if (info->id < 0) {
        log::warn("worker request failed: {}", info->error);
        if (info->kind == ReqKind::Scan) {
            dupes_vm_.state = ui::DupesVm::State::Error;
            dupes_vm_.error = L"The background worker could not start: " + widen(info->error);
            push_dupes();
        } else if (info->kind == ReqKind::Action) {
            ++recycle_worker_errors_;
            dupes_recycle_done(false, L"The background worker is not available");
        } else if (info->kind == ReqKind::Preview) {
            dupes_thumb_done(info->key, false);
        } else if (info->kind == ReqKind::SeekPreview) {
            on_preview_file({});
        }
        return;
    }
    g_req_kind[info->id] = info->kind;
    g_req_key[info->id] = info->key;
    if (info->kind == ReqKind::Scan) {
        scan_req_ = info->id;
        if (sections_ && sections_->section() != ui::Section::Duplicates) dupes_pause_scan(true);  // left meanwhile
        if (cancel_pending_) {
            cancel_pending_ = false;
            worker_send("dupes.cancel", {{"job", scan_req_}});
        }
    }
    if (info->kind == ReqKind::Action) action_req_ = info->id;
    if (auto it = g_orphans.find(info->id); it != g_orphans.end()) {
        auto evs = std::move(it->second);
        g_orphans.erase(it);
        for (auto& e : evs) on_worker_event(e.release());
    }
}

void MainWindow::on_worker_event(worker::WorkerEvent* raw) {
    std::unique_ptr<worker::WorkerEvent> ev(raw);
    auto kit = g_req_kind.find(ev->id);
    if (kit == g_req_kind.end()) {
        g_orphans[ev->id].push_back(std::move(ev));
        return;
    }
    const ReqKind kind = kit->second;
    const int64_t key = g_req_key[ev->id];
    const bool final = ev->event != "progress";
    if (final) {
        g_req_kind.erase(ev->id);
        g_req_key.erase(ev->id);
    }
    switch (kind) {
    case ReqKind::Scan:
        if (ev->event == "progress") dupes_on_progress(ev->data);
        else if (ev->event == "result") dupes_on_result(ev->data);
        else {
            scan_req_ = -1;
            dupes_vm_.summary.clear();
            dupes_vm_.state = ui::DupesVm::State::Error;
            const std::string code = ev->data.value("code", "");
            dupes_vm_.error = code == "worker_disconnected"
                                  ? L"The background worker stopped unexpectedly. Your files were not changed."
                                  : widen(ev->data.value("message", "Unknown error"));
            push_dupes();
        }
        break;
    case ReqKind::Action:
        action_req_ = -1;
        if (ev->event == "result") dupes_on_action_result(ev->data);
        else {
            ++recycle_worker_errors_;
            dupes_recycle_done(false, widen(ev->data.value("message", "The worker reported an error")));
        }
        break;
    case ReqKind::Preview:
        if (ev->event == "result") decode_thumb(*thumbs_, hwnd_, widen(ev->data.value("file", "")), key);
        else if (final) dupes_thumb_done(key, false);
        break;
    case ReqKind::SeekPreview:
        if (ev->event == "result") on_preview_file(widen(ev->data.value("file", "")));
        else if (final) on_preview_file({});
        break;
    case ReqKind::Other: break;
    }
}

void MainWindow::on_image_ready(LPARAM lp) {
    std::unique_ptr<ImageReady> r(reinterpret_cast<ImageReady*>(lp));
    if (!sections_) return;
    if (r->purpose == ImageReady::Purpose::Thumb) {
        if (r->w > 0 && thumbs_loading_.contains(r->key)) sections_->set_image(r->key, r->bgra.data(), r->w, r->h, r->w * 4);
        dupes_thumb_done(r->key, r->w > 0);
        return;
    }
    // OCR page image.
    if (!r->error.empty()) {
        ocr_vm_.busy = false;
        ocr_vm_.error = r->error;
        push_ocr_page();
        return;
    }
    auto frame = std::make_shared<core::RawFrame>();
    frame->width = r->w;
    frame->height = r->h;
    frame->stride = r->w * 4;
    frame->bgra = std::move(r->bgra);
    sections_->set_image(kOcrImageKey, frame->bgra.data(), frame->width, frame->height, frame->stride);
    ocr_page_frame_ = frame;
    ocr_vm_.source = r->source;
    ocr_page_region_.reset();
    ocr_page_run();
}

// ----- duplicate finder --------------------------------------------------------------------------

void MainWindow::dupes_choose_and_scan() {
    if (dupes_vm_.state == ui::DupesVm::State::Scanning) return;
    auto roots = pick_folders(hwnd_);
    log::info("duplicate scan: {} folder(s) chosen", roots.size());
    if (roots.empty()) return;
    dupes_start_scan(std::move(roots));
}

void MainWindow::dupes_start_scan(std::vector<std::filesystem::path> roots) {
    scan_roots_ = std::move(roots);
    nlohmann::json jr = nlohmann::json::array();
    for (const auto& r : scan_roots_) jr.push_back(narrow(r.wstring()));
    dup_groups_.clear();
    dup_view_map_.clear();
    recycle_failures_.clear();
    sections_->clear_images(kFirstThumbKey, std::numeric_limits<int64_t>::max());
    thumbs_loading_.clear();
    thumbs_failed_.clear();
    dupes_vm_ = {};
    cancel_pending_ = false;
    dupes_vm_.state = ui::DupesVm::State::Scanning;
    dupes_vm_.phase = L"Starting the background worker\u2026";
    std::wstring where;
    for (size_t i = 0; i < scan_roots_.size() && i < 3; ++i)
        where += (i ? L", " : L"") + scan_roots_[i].wstring();
    if (scan_roots_.size() > 3) where += std::format(L" and {} more", scan_roots_.size() - 3);
    dupes_vm_.summary = L"Scanning " + where;
    push_dupes();
    worker_send_kind("dupes.scan",
                     {{"roots", jr},
                      {"videos", true},
                      {"images", true},
                      {"audio", false},
                      {"other", false},
                      {"exact", true},
                      {"similar_videos", true},
                      {"similar_images", true},
                      {"include_subfolders", true}},
                     static_cast<int>(ReqKind::Scan));
}

void MainWindow::dupes_on_progress(const nlohmann::json& d) {
    if (dupes_vm_.state != ui::DupesVm::State::Scanning) return;
    const std::string phase = d.value("phase", "");
    if (dupes_vm_.phase != L"Cancelling\u2026") dupes_vm_.phase = phase_label(phase);
    const auto fd = d.value("files_done", uint64_t{0}), ft = d.value("files_total", uint64_t{0});
    const auto bd = d.value("bytes_done", uint64_t{0}), bt = d.value("bytes_total", uint64_t{0});
    if (phase == "enumerate") {
        dupes_vm_.progress = -1;
        dupes_vm_.progress_text = human_count(ft) + L" files found";
    } else if ((phase == "quick_hash" || phase == "full_hash") && bt > 0) {
        dupes_vm_.progress = static_cast<double>(bd) / static_cast<double>(bt);
        dupes_vm_.progress_text = human_size(bd) + L" / " + human_size(bt);
    } else {
        dupes_vm_.progress = ft > 0 ? static_cast<double>(fd) / static_cast<double>(ft) : -1;
        dupes_vm_.progress_text = ft > 0 ? human_count(fd) + L" / " + human_count(ft) + L" files" : L"";
    }
    dupes_vm_.current = widen(d.value("current_file", ""));
    push_dupes();
}

void MainWindow::dupes_on_result(const nlohmann::json& d) {
    scan_req_ = -1;
    dup_groups_.clear();
    const auto none = nlohmann::json::array();
    const auto list = [&none](const nlohmann::json& j, const char* key) -> const nlohmann::json& {
        const auto it = j.find(key);
        return it != j.end() && it->is_array() ? *it : none;  // by reference: a big scan is megabytes of JSON
    };
    for (const auto& jg : list(d, "groups")) {
        DupGroup g;
        g.match = jg.value("match", "");
        g.distance = jg.value("distance", 0.0);
        g.best = jg.value("best_index", 0);
        for (const auto& ji : list(jg, "items")) {
            DupFile f;
            f.path = widen(ji.value("path", ""));
            f.kind = ji.value("kind", "");
            f.size = ji.value("size", uint64_t{0});
            f.duration = ji.value("duration", 0.0);
            f.width = ji.value("width", 0);
            f.height = ji.value("height", 0);
            f.bitrate = ji.value("bitrate", int64_t{0});
            f.thumb_key = g.match == "exact" && !g.items.empty() ? g.items.front().thumb_key : next_thumb_key_++;
            g.items.push_back(std::move(f));
        }
        if (g.items.size() >= 2) dup_groups_.push_back(std::move(g));
    }
    const auto& st = d.value("stats", nlohmann::json::object());
    const size_t skipped = list(d, "skipped").size();
    int vg = 0, ig = 0;
    for (const auto& g : dup_groups_) (g.is_video() ? vg : ig)++;
    dupes_vm_.state = ui::DupesVm::State::Results;
    std::wstring where;
    for (size_t i = 0; i < scan_roots_.size() && i < 2; ++i) where += (i ? L" and " : L"") + scan_roots_[i].wstring();
    if (scan_roots_.size() > 2) where += std::format(L" (+{})", scan_roots_.size() - 2);
    dupes_vm_.cancelled = d.value("cancelled", false);
    scan_summary_ = std::format(L"{} {} files in {}{}",
                                    dupes_vm_.cancelled ? L"Stopped early. Found" : L"Scanned",
                                    human_count(st.value("files_scanned", uint64_t{0})), where,
                                skipped ? std::format(L" \u00B7 {} unreadable", skipped) : std::wstring());
    dupes_update_summary();
    if (dupes_vm_.tab == 0 && vg == 0 && ig > 0) dupes_vm_.tab = 1;  // open the tab that has results
    push_dupes();
}

// Loads thumbnails for the cards on screen, a few at a time. Cards scrolled past are never loaded, and
// nothing is loaded while files are being moved: both would compete for the same disk.
void MainWindow::dupes_request_thumbs() {
    if (!sections_ || sections_->section() != ui::Section::Duplicates || dupes_vm_.busy) return;
    sections_->trim_images(kFirstThumbKey, kMaxThumbs);
    for (const int64_t tag : sections_->missing_thumbs()) {
        if (thumbs_loading_.size() >= kThumbsAtOnce) return;
        const int vg = ui::group_of(tag);
        if (vg >= static_cast<int>(dup_view_map_.size())) return;
        const auto& f = dup_groups_[static_cast<size_t>(dup_view_map_[static_cast<size_t>(vg)])]
                            .items[static_cast<size_t>(ui::item_of(tag))];
        if (f.removed || thumbs_failed_.contains(f.thumb_key) || !thumbs_loading_.insert(f.thumb_key).second) continue;
        if (f.kind == "image") {  // WIC directly: fast, and covers HEIC/WebP/AVIF/RAW codecs
            decode_thumb(*thumbs_, hwnd_, f.path, f.thumb_key);
        } else {  // video: a frame at 10% from the worker's seek-preview cache
            worker_send_kind("thumbs.seek_preview",
                             {{"path", narrow(f.path.wstring())},
                              {"time", f.duration > 0 ? std::min(f.duration * 0.1, 30.0) : 0.0},
                              {"exact", false},  // the nearest keyframe is as good on a card, and far faster
                              {"max_edge", kThumbEdge},
                              {"cache_mb", settings_.preview_cache_mb}},
                             static_cast<int>(ReqKind::Preview), f.thumb_key);
        }
    }
}

void MainWindow::dupes_thumb_done(int64_t key, bool ok) {
    if (thumbs_loading_.erase(key) == 0) return;  // from an older scan
    if (!ok) thumbs_failed_.insert(key);
    dupes_request_thumbs();
}

// Leaving the page stops the work without losing it: the worker waits, and carries on afterwards.
void MainWindow::dupes_pause_scan(bool pause) {
    if (dupes_vm_.state == ui::DupesVm::State::Scanning && scan_req_ >= 0)
        worker_send(pause ? "dupes.pause" : "dupes.resume", {{"job", scan_req_}});
}

void MainWindow::dupes_confirm_recycle(std::vector<std::pair<int, int>> items) {
    if (dupes_vm_.busy || items.empty()) return;
    // Second line of defence behind the selection rules: never empty a group.
    std::map<int, int64_t> per_group;
    for (auto [g, i] : items) ++per_group[g];
    for (auto [g, n] : per_group)
        if (n >= std::ranges::count(dup_groups_[static_cast<size_t>(g)].items, false, &DupFile::removed)) {
            osd(L"One copy must stay", L"Every group keeps at least one file");
            return;
        }
    pending_recycle_ = std::move(items);
    ui::ConfirmVm c;
    const size_t n = pending_recycle_.size();
    c.title = n == 1 ? L"Move 1 file to the Recycle Bin?" : std::format(L"Move {} files to the Recycle Bin?", n);
    uint64_t total = 0;
    for (size_t k = 0; k < n; ++k) {
        const auto& f = dup_groups_[static_cast<size_t>(pending_recycle_[k].first)]
                            .items[static_cast<size_t>(pending_recycle_[k].second)];
        total += f.size;
        if (k < 5) c.lines.push_back(f.path.filename().wstring() + L"  \u00B7  " + human_size(f.size));
    }
    if (n > 5) c.lines.push_back(std::format(L"and {} more", n - 5));
    c.lines.push_back(L"");
    c.lines.push_back(L"Frees " + human_size(total) + L". You can restore files from the Recycle Bin.");
    c.lines.push_back(L"At least one copy in every group is kept.");
    c.confirm_label = L"Move to Recycle Bin";
    dupes_vm_.confirm = std::move(c);
    push_dupes();
}

// Files go one at a time, so one that is locked or missing never stops the others. The worker does all
// disk access, including the check that another copy still exists: a sleeping drive must not block the UI.
void MainWindow::dupes_recycle_next() {
    if (recycle_next_ >= pending_recycle_.size()) {
        dupes_recycle_finish();
        return;
    }
    const auto [gi, i] = pending_recycle_[recycle_next_++];
    const auto& g = dup_groups_[static_cast<size_t>(gi)];
    auto keep = nlohmann::json::array();
    for (const auto& o : g.items)
        if (!o.removed && !o.queued) keep.push_back(narrow(o.path.wstring()));
    push_dupes();
    worker_send_kind("dupes.action",
                     {{"action", "recycle"},
                      {"paths", nlohmann::json::array({narrow(g.items[static_cast<size_t>(i)].path.wstring())})},
                      {"keep", std::move(keep)}},
                     static_cast<int>(ReqKind::Action));
}

void MainWindow::dupes_on_action_result(const nlohmann::json& d) {
    recycle_worker_errors_ = 0;
    const auto results = d.value("results", nlohmann::json::array());
    if (results.empty()) {
        dupes_recycle_done(false, L"The worker gave no result");
        return;
    }
    const auto& r = results.front();
    dupes_recycle_done(r.value("ok", false), widen(r.value("error", "Could not move the file")),
                       r.value("gone", false));
}

void MainWindow::dupes_recycle_done(bool ok, const std::wstring& reason, bool gone) {
    if (!dupes_vm_.busy || recycle_next_ == 0 || recycle_next_ > pending_recycle_.size()) return;
    const auto [g, i] = pending_recycle_[recycle_next_ - 1];
    auto& f = dup_groups_[static_cast<size_t>(g)].items[static_cast<size_t>(i)];
    f.queued = false;
    if (ok) {
        f.removed = true;
        f.selected = f.failed = false;
        f.status = L"In Recycle Bin";
        ++recycle_ok_;
    } else {
        f.removed = gone;  // nothing left to list
        if (f.removed) f.selected = false;
        f.failed = true;
        f.status = reason;
        recycle_failures_.push_back(f.path.wstring() + L"  \u00B7  " + reason);
        log::warn("recycle failed: {} ({})", narrow(f.path.wstring()), narrow(reason));
    }
    if (recycle_worker_errors_ >= 3) {  // the worker itself is broken: don't wait for it once per file
        for (; recycle_next_ < pending_recycle_.size(); ++recycle_next_) {
            const auto [rg, ri] = pending_recycle_[recycle_next_];
            auto& rest = dup_groups_[static_cast<size_t>(rg)].items[static_cast<size_t>(ri)];
            rest.queued = false;
            recycle_failures_.push_back(rest.path.wstring() + L"  \u00B7  Not tried, the background worker keeps failing");
        }
    }
    dupes_recycle_next();
}

void MainWindow::dupes_recycle_finish() {
    dupes_vm_.busy = false;
    pending_recycle_.clear();
    recycle_next_ = 0;
    drop_removed(dup_groups_);
    dupes_update_summary();
    push_dupes();
    if (!recycle_failures_.empty()) sections_->scroll_by(-1e6f);  // the list is at the top
    const std::wstring moved = recycle_ok_ == 1 ? L"1 file moved" : std::format(L"{} files moved", recycle_ok_);
    osd(moved, recycle_failures_.empty() ? L"Recycle Bin" : std::format(L"{} not moved", recycle_failures_.size()));
}

void MainWindow::dupes_update_summary() {
    const size_t n = dup_groups_.size();
    dupes_vm_.summary = std::format(L"{} \u00B7 {} duplicate group{}", scan_summary_, n, n == 1 ? L"" : L"s");
}

ui::DupGroupVm MainWindow::dup_group_vm(int view_group) const {
    const auto& g = dup_groups_[static_cast<size_t>(dup_view_map_[static_cast<size_t>(view_group)])];
    ui::DupGroupVm vg;
    const bool exact = g.match == "exact";
    const bool video = g.is_video();
    vg.title = std::format(L"Group {} \u00B7 {}", view_group + 1,
                           exact   ? (video ? L"Identical video files" : L"Identical image files")
                           : video ? L"Same video, different file"
                                   : L"Same picture, different file");
    if (exact) {
        vg.match_label = L"Exact \u00B7 100%";
    } else {
        const int pct = static_cast<int>(std::round(std::clamp(1.0 - g.distance / 64.0, 0.0, 1.0) * 100.0));
        vg.match_label = std::format(L"{}% similar", pct);
    }
    uint64_t sz = 0;
    for (size_t i = 0; i < g.items.size(); ++i) {
        sz += g.items[i].size;
        if (static_cast<int>(i) != g.best && !g.items[i].removed) ++vg.removable;
    }
    const auto& best = g.items[static_cast<size_t>(std::clamp(g.best, 0, static_cast<int>(g.items.size()) - 1))];
    vg.right_label = std::format(L"{} copies \u00B7 {}", g.items.size(), human_size(sz));
    if (video && best.duration > 0) vg.right_label = L"Duration " + ui::format_time(best.duration) + L" \u00B7 " + vg.right_label;
    return vg;
}

ui::DupItemVm MainWindow::dup_item_vm(int view_group, int item) const {
    const auto& g = dup_groups_[static_cast<size_t>(dup_view_map_[static_cast<size_t>(view_group)])];
    const auto i = static_cast<size_t>(item);
    const auto& f = g.items[i];
    const bool exact = g.match == "exact";
    const bool video = g.is_video();
    const auto& best = g.items[static_cast<size_t>(std::clamp(g.best, 0, static_cast<int>(g.items.size()) - 1))];
    const int64_t best_px = static_cast<int64_t>(best.width) * best.height;
    ui::DupItemVm it;
    it.name = f.path.filename().wstring();
    it.path = f.path.wstring();
    if (f.width > 0) it.meta = std::format(L"{}\u00D7{}", f.width, f.height);
    if (video && f.bitrate > 0)
        it.meta += std::format(L"{}{:.1f} Mbps", it.meta.empty() ? L"" : L" \u00B7 ", static_cast<double>(f.bitrate) / 1e6);
    it.meta += (it.meta.empty() ? L"" : L" \u00B7 ") + human_size(f.size);
    if (video && f.duration > 0) it.meta += L" \u00B7 " + ui::format_time(f.duration);
    it.best = item == g.best;
    it.thumb_key = f.thumb_key;
    it.removed = f.removed;
    it.selected = f.selected;
    it.failed = f.failed;
    it.status = f.status;
    if (it.best) {
        it.badge = L"Keep best";
        bool higher_res = true, higher_rate = true, larger = true;
        for (size_t j = 0; j < g.items.size(); ++j) {
            if (j == i) continue;
            const auto& o = g.items[j];
            if (static_cast<int64_t>(o.width) * o.height >= best_px) higher_res = false;
            if (o.bitrate >= f.bitrate) higher_rate = false;
            if (o.size >= f.size) larger = false;
        }
        it.note = exact        ? L"Recommended copy"
                  : higher_res ? L"Highest resolution"
                  : higher_rate ? L"Highest bitrate"
                  : larger      ? L"Largest file"
                                : L"Recommended copy";
    } else if (exact) {
        it.badge = L"Exact copy";
    } else {
        it.badge = static_cast<int64_t>(f.width) * f.height < best_px ? L"Lower quality" : L"Similar";
    }
    return it;
}

void MainWindow::push_dupes() {
    if (!sections_) return;
    dup_view_map_.clear();
    ui::DupesVm vm = dupes_vm_;
    uint64_t selected_bytes = 0;
    for (size_t gi = 0; gi < dup_groups_.size(); ++gi) {
        const auto& g = dup_groups_[gi];
        (g.is_video() ? vm.video_groups : vm.image_groups)++;
        if (g.is_video() != (vm.tab == 0)) continue;
        dup_view_map_.push_back(static_cast<int>(gi));
        vm.group_sizes.push_back(static_cast<int>(g.items.size()));
        for (const auto& f : g.items)
            if (f.selected && !f.removed) {
                ++vm.selected;
                selected_bytes += f.size;
            }
    }
    vm.group = [this](int g) { return dup_group_vm(g); };
    vm.item = [this](int g, int i) { return dup_item_vm(g, i); };
    vm.all_selected = all_selected(dup_groups_, vm.tab == 0);
    if (vm.selected > 0) vm.selected_text = std::format(L"{} selected \u00B7 {}", vm.selected, human_size(selected_bytes));
    if (!vm.busy) {
        vm.failures = recycle_failures_;
    } else if (recycle_next_ > 0 && recycle_next_ <= pending_recycle_.size()) {
        const auto [g, i] = pending_recycle_[recycle_next_ - 1];
        vm.moving_name = dup_groups_[static_cast<size_t>(g)].items[static_cast<size_t>(i)].path.filename().wstring();
        vm.moving_done = static_cast<int>(recycle_next_) - 1;
        vm.moving_total = static_cast<int>(pending_recycle_.size());
    }
    sections_->set_dupes(std::move(vm));
    dupes_request_thumbs();
}

// ----- text capture page -------------------------------------------------------------------------

void MainWindow::ocr_page_capture() {
    if (ocr_thread_.joinable()) {
        osd(L"Still reading the previous image", L"Text capture");
        return;
    }
    if (image_mode_) {
        ocr_page_load(image_path_);
        return;
    }
    const auto& s = player_.state();
    if (!s.loaded || !(s.has_video || s.is_image)) {
        osd(L"Nothing to capture", L"Play a video or open an image first");
        return;
    }
    auto frame = player_.screenshot_raw(true);
    if (!frame) {
        osd(L"Couldn't grab the frame", L"Text capture");
        return;
    }
    auto shared = std::make_shared<core::RawFrame>(std::move(*frame));
    sections_->set_image(kOcrImageKey, shared->bgra.data(), shared->width, shared->height, shared->stride);
    ocr_page_frame_ = shared;
    ocr_vm_.source = s.is_image ? s.path.filename().wstring()
                                : L"Frame at " + ui::format_time(s.time_pos) + L" \u00B7 " + s.path.filename().wstring();
    ocr_page_region_.reset();
    ocr_page_run();
}

void MainWindow::ocr_page_open_image() {
    if (ocr_thread_.joinable()) {
        osd(L"Still reading the previous image", L"Text capture");
        return;
    }
    if (auto file = pick_image(hwnd_)) ocr_page_load(*file);
}

void MainWindow::ocr_page_load(const std::filesystem::path& file) {
    if (ocr_thread_.joinable()) {
        osd(L"Still reading the previous image", L"Text capture");
        return;
    }
    ocr_vm_.busy = true;
    ocr_vm_.error.clear();
    ocr_vm_.lines.clear();
    ocr_vm_.boxes.clear();
    push_ocr_page();
    tasks_->post([file, hwnd = hwnd_] {
        auto* r = new ImageReady{ImageReady::Purpose::OcrPage};
        r->source = file.filename().wstring();
        auto img = imageview::decode(file, 4096);  // Windows OCR accepts up to 10000 px
        if (img) {
            r->w = img->width;
            r->h = img->height;
            r->bgra = std::move(img->bgra);
        } else {
            r->error = L"This image could not be opened: " + widen(img.error());
        }
        if (!PostMessageW(hwnd, WM_APP_IMAGE_READY, 0, reinterpret_cast<LPARAM>(r))) delete r;
    });
}

void MainWindow::ocr_page_run() {
    if (!ocr_page_frame_) return;
    if (ocr_thread_.joinable()) {  // a player-side capture is still being read
        osd(L"Still reading the previous image", L"Text capture");
        return;
    }
    ocr_vm_.has_image = true;
    ocr_vm_.image_key = kOcrImageKey;
    ocr_vm_.img_w = ocr_page_frame_->width;
    ocr_vm_.img_h = ocr_page_frame_->height;
    ocr_vm_.region.reset();
    if (ocr_page_region_)
        ocr_vm_.region = ui::RectF{static_cast<float>(ocr_page_region_->x), static_cast<float>(ocr_page_region_->y),
                                   static_cast<float>(ocr_page_region_->w), static_cast<float>(ocr_page_region_->h)};
    ocr_vm_.lines.clear();
    ocr_vm_.boxes.clear();
    ocr_vm_.error.clear();
    ocr_vm_.busy = launch_ocr(ocr_page_frame_, ocr_page_region_, true);
    if (!ocr_vm_.busy) osd(L"Still reading the previous image", L"Text capture");
    push_ocr_page();
}

void MainWindow::on_page_ocr_done(const std::wstring& language, const std::vector<std::wstring>& lines,
                                  const std::vector<ui::RectF>& boxes, const std::wstring& error) {
    ocr_vm_.busy = false;
    ocr_vm_.lines = lines;
    ocr_vm_.boxes = boxes;
    ocr_vm_.error = lines.empty() ? error : L"";
    ocr_vm_.status = language.empty() ? L"" : language + L" \u00B7 Windows OCR";
    push_ocr_page();
}

void MainWindow::push_ocr_page() {
    if (!sections_) return;
    const auto& s = player_.state();
    ocr_vm_.can_capture = image_mode_ || (s.loaded && (s.has_video || s.is_image));
    sections_->set_ocr(ocr_vm_);
}

// ----- audio page --------------------------------------------------------------------------------

void MainWindow::refresh_audio_meta() {
    const auto& s = player_.state();
    audio_artist_ = audio_album_ = audio_format_ = L"";
    if (!s.loaded) return;
    audio_artist_ = widen(player_.get_string("metadata/by-key/Artist"));
    audio_album_ = widen(player_.get_string("metadata/by-key/Album"));
    const std::string codec = player_.get_string("audio-codec-name");
    const std::string rate = player_.get_string("audio-params/samplerate");
    const std::string ch = player_.get_string("audio-params/channel-count");
    std::wstring fmt = widen(codec);
    for (auto& c : fmt) c = static_cast<wchar_t>(towupper(c));
    if (!rate.empty()) fmt += std::format(L"{}{:.1f} kHz", fmt.empty() ? L"" : L" \u00B7 ", std::atof(rate.c_str()) / 1000.0);
    if (ch == "1") fmt += L" \u00B7 Mono";
    else if (ch == "2") fmt += L" \u00B7 Stereo";
    else if (!ch.empty()) fmt += L" \u00B7 " + widen(ch) + L" channels";
    audio_format_ = fmt;
    // Cover art (or the current video frame) for the artwork tile.
    audio_art_ = false;
    if (sections_ && !s.is_image) {
        if (auto f = player_.screenshot_raw(false)) {
            // The tile is at most 300 DIPs: keep a small copy, not a 4K frame.
            const int step = std::max(1, std::max(f->width, f->height) / 480);
            const int w = f->width / step, h = f->height / step;
            std::vector<uint8_t> thumb(static_cast<size_t>(w) * h * 4);
            for (int y = 0; y < h; ++y) {
                const uint8_t* src = f->bgra.data() + static_cast<size_t>(y) * step * f->stride;
                uint8_t* dst = thumb.data() + static_cast<size_t>(y) * w * 4;
                for (int x = 0; x < w; ++x) std::memcpy(dst + x * 4, src + static_cast<size_t>(x) * step * 4, 4);
            }
            sections_->set_image(kArtKey, thumb.data(), w, h, w * 4);
            audio_art_ = true;
        }
    }
}

void MainWindow::push_audio_page() {
    if (!sections_ || sections_->section() != ui::Section::Audio) return;
    const auto& s = player_.state();
    ui::AudioVm vm;
    vm.has_media = s.loaded;
    vm.has_video = s.has_video;
    vm.paused = s.paused;
    vm.mute = s.mute;
    vm.shuffle = playlist_.shuffle();
    vm.repeat = playlist_.repeat() == core::RepeatMode::Off ? 0 : playlist_.repeat() == core::RepeatMode::All ? 1 : 2;
    vm.title = widen(s.title.empty() ? narrow(s.path.filename().wstring()) : s.title);
    vm.artist = audio_artist_;
    vm.album = audio_album_;
    vm.format = audio_format_;
    vm.time = s.time_pos;
    vm.duration = s.duration;
    vm.volume = s.volume;
    vm.speed = s.speed;
    vm.art_key = audio_art_ ? kArtKey : 0;
    for (size_t i = 0; !image_mode_ && i < playlist_.size(); ++i) vm.queue.push_back(playlist_.items()[i].filename().wstring());
    if (auto cur = playlist_.current_index()) vm.current = static_cast<int>(*cur);
    sections_->set_audio(vm);
}

void MainWindow::on_ocr_langs(LPARAM lp) {
    std::unique_ptr<std::wstring> s(reinterpret_cast<std::wstring*>(lp));
    ocr_vm_.languages = *s;
    if (ocr_vm_.languages.find(L"bn") == std::wstring::npos)
        ocr_vm_.languages += L" \u00B7 Bangla needs an OCR language pack";
    push_ocr_page();
}

} // namespace dvexo::app
