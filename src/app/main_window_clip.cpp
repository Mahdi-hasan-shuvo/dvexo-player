// Clip export: Mark In / Mark Out, then Export writes a lossless copy of the range next to
// the source (or Videos\DVEXO when that folder is read-only). Never overwrites a file.
#include "app/main_window.h"

#include "clip/clip_plan.h"
#include "common/strings.h"
#include "core/clip_export.h"

#include <knownfolders.h>
#include <shlobj.h>

namespace dvexo::app {
namespace {

constexpr UINT WM_APP_CLIP_DONE = WM_APP + 5;

struct ClipOutcome {
    bool ok = false;
    std::filesystem::path output;
    std::wstring error;
};

bool folder_writable(const std::filesystem::path& dir) {
    const auto probe = dir / L".dvexo-write-test";
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

std::filesystem::path videos_folder() {
    PWSTR p = nullptr;
    std::filesystem::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &p))) out = std::filesystem::path(p) / L"DVEXO";
    CoTaskMemFree(p);
    return out;
}

} // namespace

void MainWindow::export_clip() {
    const auto& s = player_.state();
    if (!s.loaded || s.is_image) {
        osd(L"Nothing to export", L"Clip");
        return;
    }
    if (clip_thread_.joinable()) {
        osd(L"An export is already running", L"Clip");
        return;
    }
    if (!mark_in_ || !mark_out_) {
        osd(L"Set In (I) and Out (O) first", L"Clip");
        return;
    }
    clip::CutRequest cut;
    cut.in_s = *mark_in_;
    cut.out_s = *mark_out_;
    cut.duration_s = s.duration;
    cut.mode = clip::CutMode::Lossless;
    auto plan = clip::plan_cut(cut);
    if (!plan) {
        osd(L"Can't export", widen(plan.error()));
        return;
    }
    const std::filesystem::path src = s.path;
    std::wstring ext = extension_of(src.wstring());
    if (ext != L"mp4" && ext != L"mkv" && ext != L"webm" && ext != L"mov") ext = L"mkv";
    std::filesystem::path dir = src.parent_path();
    if (!folder_writable(dir)) {
        dir = videos_folder();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
    }
    const auto out = clip::unique_output_path(dir, clip::clip_file_name(src, plan->start_s, plan->end_s, ext));
    core::ClipExportRequest req{src, out, plan->start_s, plan->end_s, -1, ext == L"mkv"};
    for (const auto& t : s.tracks)  // keep the audio track the user is listening to
        if (t.type == core::TrackType::Audio && t.selected) req.audio_track = static_cast<int>(t.id);
    osd(L"Exporting\u2026", L"Clip \u00B7 lossless");
    clip_cancel_ = false;
    clip_thread_ = std::thread([this, req, hwnd = hwnd_] {
        auto* o = new ClipOutcome;
        o->output = req.output;
        try {
            auto st = core::export_clip_lossless(req, {}, &clip_cancel_);
            o->ok = st.ok();
            if (!st) o->error = widen(st.error());
        } catch (const std::exception& e) {
            o->error = widen(e.what());
        }
        if (!PostMessageW(hwnd, WM_APP_CLIP_DONE, 0, reinterpret_cast<LPARAM>(o))) delete o;
    });
}

void MainWindow::on_clip_done(LPARAM lp) {
    if (clip_thread_.joinable()) clip_thread_.join();
    std::unique_ptr<ClipOutcome> o(reinterpret_cast<ClipOutcome*>(lp));
    if (o->ok) osd(L"Clip saved", o->output.filename().wstring());
    else osd(L"Export failed", o->error);
}

} // namespace dvexo::app
