// FrameGrabber implementation: libmpv with vo=libmpv + MPV_RENDER_API_TYPE_SW.
//
// Flow per file:
//   open()      loadfile (paused) -> START_FILE -> FILE_LOADED (read tracks/duration)
//               -> first frame (rendered at once, see note) -> PLAYBACK_RESTART.
//   grab_at()   seek absolute+keyframes -> PLAYBACK_RESTART + a new frame -> render.
// Note: vo_libmpv blocks its VO thread (up to ~200 ms) until the client renders a
// queued frame, so every MPV_RENDER_UPDATE_FRAME is rendered immediately.
//
// One mpv core is reused across open() calls (cheaper for batch scans). Any timeout
// destroys the core so the next open() starts clean.
#include "core/frame_grabber.h"

#include "common/paths.h"
#include "common/strings.h"
#include "common/vulkan_loader.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/stream_cb.h>
#include <mutex>
#include <string>

#include <windows.h>

namespace dvexo::core {

namespace {

using Clock = std::chrono::steady_clock;
constexpr char kProtocol[] = "dvexostream";
constexpr auto kFrameAfterRestartGrace = std::chrono::milliseconds(300);

// ---- custom stream plumbing ------------------------------------------------------

struct SharedSource {
    std::shared_ptr<ByteSource> source;
    std::mutex mu; // ByteSource calls are serialised
};

struct StreamSlot { // mpv_stream_cb_add_ro user_data; outlives the mpv core
    std::mutex mu;
    std::shared_ptr<SharedSource> current;
};

struct StreamCookie {
    std::shared_ptr<SharedSource> shared;
    uint64_t pos = 0;
    std::atomic<bool> cancelled{false};
};

int64_t stream_read(void* cookie, char* buf, uint64_t n) {
    auto* c = static_cast<StreamCookie*>(cookie);
    if (c->cancelled.load()) return -1;
    std::lock_guard lk(c->shared->mu);
    int64_t r = c->shared->source->read_at(c->pos, buf, n);
    if (r > 0) c->pos += static_cast<uint64_t>(r);
    return r < 0 ? -1 : r;
}

int64_t stream_seek(void* cookie, int64_t offset) {
    auto* c = static_cast<StreamCookie*>(cookie);
    if (c->cancelled.load() || offset < 0) return MPV_ERROR_GENERIC;
    c->pos = static_cast<uint64_t>(offset);
    return offset;
}

int64_t stream_size(void* cookie) {
    auto* c = static_cast<StreamCookie*>(cookie);
    std::lock_guard lk(c->shared->mu);
    int64_t s = c->shared->source->size();
    return s < 0 ? MPV_ERROR_UNSUPPORTED : s;
}

void stream_close(void* cookie) {
    delete static_cast<StreamCookie*>(cookie);
}

void stream_cancel(void* cookie) {
    static_cast<StreamCookie*>(cookie)->cancelled.store(true);
}

int stream_open(void* user_data, char* /*uri*/, mpv_stream_cb_info* info) {
    auto* slot = static_cast<StreamSlot*>(user_data);
    std::shared_ptr<SharedSource> shared;
    {
        std::lock_guard lk(slot->mu);
        shared = slot->current;
    }
    if (!shared) return MPV_ERROR_LOADING_FAILED;
    auto* c = new StreamCookie;
    c->shared = std::move(shared);
    info->cookie = c;
    info->read_fn = stream_read;
    info->seek_fn = stream_seek;
    info->size_fn = stream_size;
    info->close_fn = stream_close;
    info->cancel_fn = stream_cancel;
    return 0;
}

// Plain Win32 file reader, used for paths longer than MAX_PATH (mpv's own file
// stream does not add the \\?\ prefix).
class FileByteSource final : public ByteSource {
public:
    explicit FileByteSource(HANDLE h) : h_(h) {}
    ~FileByteSource() override { CloseHandle(h_); }
    int64_t read_at(uint64_t offset, void* buf, uint64_t n) override {
        OVERLAPPED ov{};
        ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
        ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
        DWORD want = static_cast<DWORD>(std::min<uint64_t>(n, 1u << 24));
        DWORD got = 0;
        if (!ReadFile(h_, buf, want, &got, &ov)) {
            return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
        }
        return got;
    }
    int64_t size() override {
        LARGE_INTEGER li{};
        return GetFileSizeEx(h_, &li) ? li.QuadPart : -1;
    }

private:
    HANDLE h_;
};

// ---- small helpers ---------------------------------------------------------------

double get_double(mpv_handle* m, const char* name, double fallback = 0.0) {
    double v = 0;
    return mpv_get_property(m, name, MPV_FORMAT_DOUBLE, &v) >= 0 ? v : fallback;
}

int64_t get_int(mpv_handle* m, const char* name, int64_t fallback = 0) {
    int64_t v = 0;
    return mpv_get_property(m, name, MPV_FORMAT_INT64, &v) >= 0 ? v : fallback;
}

const mpv_node* map_get(const mpv_node& map, const char* key) {
    if (map.format != MPV_FORMAT_NODE_MAP) return nullptr;
    for (int i = 0; i < map.u.list->num; ++i) {
        if (std::strcmp(map.u.list->keys[i], key) == 0) return &map.u.list->values[i];
    }
    return nullptr;
}

bool node_flag(const mpv_node* n) {
    return n && n->format == MPV_FORMAT_FLAG && n->u.flag;
}

int64_t node_int(const mpv_node* n) {
    return n && n->format == MPV_FORMAT_INT64 ? n->u.int64 : 0;
}

double node_double(const mpv_node* n) {
    if (n && n->format == MPV_FORMAT_DOUBLE) return n->u.double_;
    return n && n->format == MPV_FORMAT_INT64 ? static_cast<double>(n->u.int64) : 0.0;
}

bool node_is(const mpv_node* n, const char* s) {
    return n && n->format == MPV_FORMAT_STRING && std::strcmp(n->u.string, s) == 0;
}

std::string format_error(const char* what, int err) {
    return std::string(what) + ": " + mpv_error_string(err);
}

} // namespace

// ---- Impl ------------------------------------------------------------------------

struct FrameGrabber::Impl {
    GrabOptions opt;
    mpv_handle* mpv = nullptr;
    mpv_render_context* rctx = nullptr;
    StreamSlot slot;

    // Wakeups from mpv threads (events + render updates).
    std::mutex wake_mu;
    std::condition_variable wake_cv;
    uint64_t wake_seq = 0;

    // Per-file state (reset on START_FILE).
    bool loading = false;
    int64_t entry_id = -1;
    bool file_loaded = false;
    bool ended = false;
    int end_error = 0;
    int restarts = 0;
    int frames_rendered = 0;
    bool frame_pending = false; // mpv queued a frame we have not rendered yet
    int64_t dw = 0, dh = 0;     // display size from the track list (see render_current)
    bool shutdown = false;

    bool is_open = false;
    bool is_image = false;
    MediaProbe probe;
    Frame last;             // most recently rendered frame
    double last_pos = -1.0; // requested position of `last` (-1 = none)

    std::vector<uint8_t> render_buf; // 64-byte aligned work area

    explicit Impl(GrabOptions o) : opt(o) {
        opt.max_edge = std::clamp(opt.max_edge, 16, 8192);
        opt.timeout_ms = std::max(opt.timeout_ms, 100);
    }
    ~Impl() { destroy(); }

    static void on_wakeup(void* d) {
        auto* self = static_cast<Impl*>(d);
        {
            std::lock_guard lk(self->wake_mu);
            ++self->wake_seq;
        }
        self->wake_cv.notify_all();
    }

    Status ensure_core() {
        if (mpv) return ok_status();
        shutdown = false;
        ensure_vulkan_loader();
        mpv = mpv_create();
        if (!mpv) return Error{"mpv_create failed"};
        // Required options: failure here is a hard error.
        const std::pair<const char*, const char*> required[] = {
            {"config", "no"},       {"vo", "libmpv"},
            {"ao", "null"},         {"pause", "yes"},
            {"keep-open", "yes"},   {"idle", "yes"},
            {"hr-seek", "no"},      {"sid", "no"},
            {"load-scripts", "no"}, {"input-default-bindings", "no"},
            {"terminal", "no"},     {"hwdec", opt.hwdec ? "auto-copy-safe" : "no"},
            {"keepaspect", "no"}, // we size the target to the display aspect ourselves
        };
        for (auto& [k, v] : required) {
            int r = mpv_set_option_string(mpv, k, v);
            if (r < 0) {
                destroy();
                return Error{format_error(k, r)};
            }
        }
        // Best-effort options (names vary across mpv versions).
        const std::pair<const char*, const char*> optional[] = {
            {"osc", "no"},
            {"ytdl", "no"},
            {"input-vo-keyboard", "no"},
            {"cache", "no"},
            {"demuxer-max-bytes", "8MiB"},
            {"demuxer-max-back-bytes", "0"},
            {"demuxer-readahead-secs", "0"},
            {"vd-lavc-fast", "yes"},
            {"sub-auto", "no"},
            {"audio-file-auto", "no"},
            {"cover-art-auto", "no"},
            {"autoload-files", "no"},
            {"load-stats-overlay", "no"},
            {"load-osd-console", "no"},
            {"load-console", "no"},
            {"load-auto-profiles", "no"},
            {"load-select", "no"},
            {"load-commands", "no"},
            {"load-context-menu", "no"},
            {"load-positioning", "no"},
            {"resume-playback", "no"},
            {"image-display-duration", "inf"},
            {"network-timeout", "3"},
            {"audio-display", "no"},
        };
        for (auto& [k, v] : optional)
            mpv_set_option_string(mpv, k, v);

        int r = mpv_initialize(mpv);
        if (r < 0) {
            destroy();
            return Error{format_error("mpv_initialize", r)};
        }
        r = mpv_stream_cb_add_ro(mpv, kProtocol, &slot, stream_open);
        if (r < 0) {
            destroy();
            return Error{format_error("mpv_stream_cb_add_ro", r)};
        }
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_SW)},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        r = mpv_render_context_create(&rctx, mpv, params);
        if (r < 0) {
            rctx = nullptr;
            destroy();
            return Error{format_error("mpv_render_context_create", r)};
        }
        // Diagnostics only: DVEXO_MPV_LOG=v (or debug/info/warn) prints mpv's log to stderr.
        if (char lvl[16]{}; GetEnvironmentVariableA("DVEXO_MPV_LOG", lvl, sizeof lvl) > 0) {
            mpv_request_log_messages(mpv, lvl);
        }
        mpv_set_wakeup_callback(mpv, &Impl::on_wakeup, this);
        mpv_render_context_set_update_callback(rctx, &Impl::on_wakeup, this);
        return ok_status();
    }

    void destroy() {
        if (rctx) {
            mpv_render_context_free(rctx);
            rctx = nullptr;
        }
        if (mpv) {
            mpv_set_wakeup_callback(mpv, nullptr, nullptr);
            mpv_terminate_destroy(mpv);
            mpv = nullptr;
        }
        std::lock_guard lk(slot.mu);
        slot.current.reset();
        is_open = false;
    }

    void handle(mpv_event* e) {
        switch (e->event_id) {
        case MPV_EVENT_START_FILE:
            if (loading && entry_id < 0) {
                entry_id = static_cast<mpv_event_start_file*>(e->data)->playlist_entry_id;
                file_loaded = ended = false;
                end_error = 0;
                restarts = frames_rendered = 0;
            }
            break;

        case MPV_EVENT_FILE_LOADED:
            if (entry_id >= 0) file_loaded = true;
            break;
        case MPV_EVENT_END_FILE: {
            auto* ef = static_cast<mpv_event_end_file*>(e->data);
            if (entry_id >= 0 && ef->playlist_entry_id == entry_id) {
                ended = true;
                end_error = ef->reason == MPV_END_FILE_REASON_ERROR ? ef->error : MPV_ERROR_NOTHING_TO_PLAY;
            }
            break;
        }
        case MPV_EVENT_PLAYBACK_RESTART:
            if (file_loaded) ++restarts;
            break;
        case MPV_EVENT_SHUTDOWN:
            shutdown = true;
            break;
        case MPV_EVENT_LOG_MESSAGE: {
            auto* m = static_cast<mpv_event_log_message*>(e->data);
            std::fprintf(stderr, "[mpv/%s] %s: %s", m->level, m->prefix, m->text);
            break;
        }
        default:
            break;
        }
    }

    // Drain events; render any new frame. Never blocks.
    void pump() {
        if (!mpv) return;
        for (;;) {
            mpv_event* e = mpv_wait_event(mpv, 0);
            if (e->event_id == MPV_EVENT_NONE) break;
            handle(e);
        }
        if (rctx && (mpv_render_context_update(rctx) & MPV_RENDER_UPDATE_FRAME)) frame_pending = true;
        if (!frame_pending) return;
        if (!file_loaded) {
            // A frame from the previous file (or a flush) while the next one loads:
            // render it into scratch memory just to release the VO thread.
            render_discard();
            frame_pending = false;
        } else if (render_current()) {
            frame_pending = false;
            ++frames_rendered;
        }
    }

    // Wait until pred() holds, the file ends/fails, or the deadline passes.
    template <typename Pred> bool wait_until(Pred pred, Clock::time_point deadline) {
        uint64_t seen = 0;
        for (;;) {
            {
                std::lock_guard lk(wake_mu);
                seen = wake_seq;
            }
            pump();
            if (pred()) return true;
            if (ended || shutdown) return false;
            std::unique_lock lk(wake_mu);
            if (!wake_cv.wait_until(lk, deadline, [&] { return wake_seq != seen; })) {
                lk.unlock();
                pump();
                return pred();
            }
        }
    }

    void render_discard() {
        alignas(64) static thread_local uint8_t scratch[16 * 16 * 4];
        int size[2] = {16, 16};
        size_t stride = 64;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_SW_SIZE, size},      {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char*>("bgr0")},
            {MPV_RENDER_PARAM_SW_STRIDE, &stride}, {MPV_RENDER_PARAM_SW_POINTER, scratch},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(rctx, params);
    }

    // Render the current video frame at a size that fits max_edge (never upscaled).
    // The size comes from the track list read at FILE_LOADED: a synchronous
    // mpv_get_property("dwidth") here would wait on the VO thread, which itself waits
    // (up to 200 ms) for this very render. That poll is only a last resort.
    bool render_current() {
        if (dw <= 0 || dh <= 0) {
            dw = get_int(mpv, "dwidth");
            dh = get_int(mpv, "dheight");
        }
        if (dw <= 0 || dh <= 0) return false;
        double scale =
            std::min(1.0, static_cast<double>(opt.max_edge) / static_cast<double>(std::max(dw, dh)));
        int w = std::max(1, static_cast<int>(std::lround(static_cast<double>(dw) * scale)));
        int h = std::max(1, static_cast<int>(std::lround(static_cast<double>(dh) * scale)));
        size_t stride = (static_cast<size_t>(w) * 4 + 63) & ~size_t{63};
        render_buf.resize(stride * static_cast<size_t>(h) + 64);
        auto base = reinterpret_cast<uintptr_t>(render_buf.data());
        auto* ptr = reinterpret_cast<uint8_t*>((base + 63) & ~uintptr_t{63});

        int size[2] = {w, h};
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_SW_SIZE, size},      {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char*>("bgr0")},
            {MPV_RENDER_PARAM_SW_STRIDE, &stride}, {MPV_RENDER_PARAM_SW_POINTER, ptr},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        if (mpv_render_context_render(rctx, params) < 0) return false;

        last.width = w;
        last.height = h;
        last.stride = w * 4;
        last.bgra.resize(static_cast<size_t>(last.stride) * static_cast<size_t>(h));
        for (int y = 0; y < h; ++y) {
            const uint8_t* src = ptr + stride * static_cast<size_t>(y);
            uint8_t* dst = last.bgra.data() + static_cast<size_t>(last.stride) * static_cast<size_t>(y);
            std::memcpy(dst, src, static_cast<size_t>(last.stride));
            for (int x = 0; x < w; ++x)
                dst[x * 4 + 3] = 255; // "0" byte is garbage per render.h
        }
        if (probe.width == 0) {
            probe.width = static_cast<int>(dw);
            probe.height = static_cast<int>(dh);
        }
        return true;
    }

    void read_tracks() {
        mpv_node node{};
        if (mpv_get_property(mpv, "track-list", MPV_FORMAT_NODE, &node) < 0) return;
        if (node.format == MPV_FORMAT_NODE_ARRAY) {
            for (int i = 0; i < node.u.list->num; ++i) {
                const mpv_node& t = node.u.list->values[i];
                const mpv_node* type = map_get(t, "type");
                if (node_is(type, "audio")) probe.has_audio = true;
                if (node_is(type, "video") && !node_flag(map_get(t, "albumart"))) {
                    if (!probe.has_video) {
                        probe.has_video = true;
                        is_image = node_flag(map_get(t, "image"));
                        // Display size = coded size corrected for pixel aspect and rotation
                        // (mirrors mpv's own d_w/d_h rule).
                        int64_t w = node_int(map_get(t, "demux-w")), h = node_int(map_get(t, "demux-h"));
                        double par = node_double(map_get(t, "demux-par"));
                        if (par > 0 && std::abs(par - 1.0) > 1e-3 && w > 0 && h > 0) {
                            if (par > 1.0)
                                w = std::llround(static_cast<double>(w) * par);
                            else
                                h = std::llround(static_cast<double>(h) / par);
                        }
                        int64_t rot = node_int(map_get(t, "demux-rotation"));
                        if (rot % 180 == 90) std::swap(w, h);
                        dw = w;
                        dh = h;
                        probe.width = static_cast<int>(w);
                        probe.height = static_cast<int>(h);
                    }
                }
            }
        }
        mpv_free_node_contents(&node);
    }

    Result<MediaProbe> load(const std::string& url) {
        if (auto s = ensure_core(); !s) return Error{s.error()};
        const auto deadline = Clock::now() + std::chrono::milliseconds(opt.timeout_ms);

        pump(); // drop stale events from a previous file
        probe = {};
        last = {};
        last_pos = -1.0;
        is_image = false;
        dw = dh = 0;
        loading = true;
        entry_id = -1;
        file_loaded = ended = false;
        end_error = 0;
        restarts = frames_rendered = 0;
        frame_pending = false;

        const char* cmd[] = {"loadfile", url.c_str(), "replace", nullptr};
        if (int r = mpv_command(mpv, cmd); r < 0) {
            loading = false;
            return Error{format_error("loadfile", r)};
        }
        bool ok = wait_until([&] { return file_loaded; }, deadline);
        if (!ok) return fail_load("open");

        read_tracks();
        probe.duration_s = std::max(0.0, get_double(mpv, "duration"));
        if (is_image) probe.duration_s = 0.0;
        probe.fps = get_double(mpv, "container-fps");
        if (probe.fps <= 0) probe.fps = get_double(mpv, "estimated-vf-fps");
        int64_t bitrate = get_int(mpv, "video-bitrate");
        int64_t file_size = get_int(mpv, "file-size");
        if (bitrate <= 0 && file_size > 0 && probe.duration_s > 0.05) {
            bitrate = static_cast<int64_t>(static_cast<double>(file_size) * 8.0 / probe.duration_s);
        }
        probe.bitrate = std::max<int64_t>(0, bitrate);

        if (probe.has_video) {
            // First frame + initial restart, so later seeks are unambiguous.
            ok = wait_until([&] { return frames_rendered > 0 && restarts > 0; }, deadline);
            if (!ok && frames_rendered == 0) return fail_load("first frame");
            last_pos = 0.0;
        }
        loading = false;
        is_open = true;
        return probe;
    }

    Error fail_load(const char* stage) {
        loading = false;
        std::string msg;
        if (ended) {
            msg = std::string(stage) + ": " + mpv_error_string(end_error);
            close_file();
        } else {
            msg = std::string(stage) + ": timed out";
            destroy(); // the core may be wedged; start fresh next time
        }
        return Error{msg};
    }

    void close_file() {
        if (mpv && is_open) {
            const char* cmd[] = {"stop", nullptr};
            mpv_command(mpv, cmd);
        }
        is_open = false;
        std::lock_guard lk(slot.mu);
        slot.current.reset();
    }

    Result<Frame> grab(double seconds, bool exact) {
        if (!is_open || !mpv) return Error{"no file open"};
        if (!probe.has_video) return Error{"no video stream"};
        if (probe.duration_s > 0) seconds = std::min(seconds, std::max(0.0, probe.duration_s - 0.1));
        if (is_image ||
            (!exact && last_pos >= 0 && std::abs(seconds - last_pos) < 1e-3 && !last.bgra.empty())) {
            if (last.bgra.empty()) return Error{"no frame decoded"};
            return last;
        }
        const auto deadline = Clock::now() + std::chrono::milliseconds(opt.timeout_ms);
        pump();
        const int restarts0 = restarts;
        const int frames0 = frames_rendered;
        std::string pos = std::to_string(seconds);
        const char* cmd[] = {"seek", pos.c_str(), exact ? "absolute+exact" : "absolute+keyframes", nullptr};
        if (int r = mpv_command(mpv, cmd); r < 0) return Error{format_error("seek", r)};

        bool ok = wait_until([&] { return restarts > restarts0 && frames_rendered > frames0; }, deadline);
        if (!ok && restarts > restarts0 && !ended && !shutdown) {
            // Restarted without a new frame (seek landed on the frame already shown).
            auto grace = std::min(deadline, Clock::now() + kFrameAfterRestartGrace);
            ok = wait_until([&] { return frames_rendered > frames0; }, grace);
            if (!ok && render_current()) ok = true;
        }
        if (!ok) {
            if (ended || shutdown) {
                std::string msg = "seek: " + std::string(mpv_error_string(end_error));
                close_file();
                return Error{msg};
            }
            destroy();
            return Error{"seek: timed out"};
        }
        last_pos = seconds;
        return last;
    }
};

// ---- public API ------------------------------------------------------------------

FrameGrabber::FrameGrabber(GrabOptions options) : impl_(std::make_unique<Impl>(options)) {}
FrameGrabber::~FrameGrabber() = default;

Result<MediaProbe> FrameGrabber::open(const std::filesystem::path& file) {
    const std::wstring lp = paths::long_path(std::filesystem::path(file).make_preferred().lexically_normal());
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(lp.c_str(), GetFileExInfoStandard, &fad)) return Error{"file not found"};
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return Error{"is a directory"};
    if (fad.nFileSizeHigh == 0 && fad.nFileSizeLow == 0) return Error{"empty file"};

    if (lp.starts_with(LR"(\\?\)")) {
        HANDLE h =
            CreateFileW(lp.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return Error{"cannot open file"};
        return open_source(std::make_shared<FileByteSource>(h), narrow(file.filename().wstring()));
    }
    impl_->close_file();
    return impl_->load(narrow(file.wstring()));
}

Result<MediaProbe> FrameGrabber::open_source(std::shared_ptr<ByteSource> source,
                                             const std::string& name_hint) {
    if (!source) return Error{"null source"};
    if (source->size() == 0) return Error{"empty file"};
    impl_->close_file();
    auto shared = std::make_shared<SharedSource>();
    shared->source = std::move(source);
    {
        std::lock_guard lk(impl_->slot.mu);
        impl_->slot.current = shared;
    }
    // The hint keeps the extension visible to mpv's probing; no path is opened.
    std::string hint;
    for (char ch : name_hint)
        hint += (ch == '/' || ch == '\\' || ch == '?' || ch == '#') ? '_' : ch;
    return impl_->load(std::string(kProtocol) + "://" + (hint.empty() ? "media" : hint));
}

Result<Frame> FrameGrabber::grab_at(double seconds, bool exact) {
    return impl_->grab(std::max(0.0, seconds), exact);
}

Result<Frame> FrameGrabber::grab_at_fraction(double fraction, bool exact) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    return impl_->grab(impl_->probe.duration_s > 0 ? impl_->probe.duration_s * fraction : 0.0, exact);
}

Result<Frame> FrameGrabber::grab_representative(double fraction) {
    if (impl_->is_image || impl_->probe.duration_s <= 0) return grab_at(0);
    // First try a cheap keyframe seek. Fallbacks use exact seeks: with sparse
    // keyframes (common in short clips) a keyframe seek lands on the same dark frame.
    struct Try {
        double fraction;
        bool exact;
    };
    const Try tries[] = {{std::clamp(fraction, 0.0, 0.95), false}, {0.30, true}, {0.50, true}};
    Result<Frame> best = Error{"no frame"};
    double best_luma = -1;
    for (const Try& t : tries) {
        auto r = grab_at_fraction(t.fraction, t.exact);
        if (!r) {
            if (!impl_->is_open) break; // file failed or core reset: do not retry blindly
            continue;
        }
        if (!is_mostly_black(r.value())) return r;
        double l = mean_luma(r.value());
        if (l > best_luma) {
            best_luma = l;
            best = std::move(r);
        }
    }
    return best;
}

void FrameGrabber::close() {
    impl_->close_file();
}

// ---- black-frame heuristics --------------------------------------------------------

namespace {
template <typename F> void sample_luma(const Frame& f, F&& fn) {
    if (f.width <= 0 || f.height <= 0 ||
        f.bgra.size() < static_cast<size_t>(f.stride) * static_cast<size_t>(f.height))
        return;
    const int steps = 48;
    for (int sy = 0; sy < steps; ++sy) {
        int y = (f.height - 1) * sy / (steps - 1);
        const uint8_t* row = f.bgra.data() + static_cast<size_t>(f.stride) * static_cast<size_t>(y);
        for (int sx = 0; sx < steps; ++sx) {
            int x = (f.width - 1) * sx / (steps - 1);
            const uint8_t* p = row + x * 4;
            fn((p[0] * 19 + p[1] * 183 + p[2] * 54) >> 8); // BT.709-ish luma
        }
    }
}
} // namespace

bool is_mostly_black(const Frame& frame, int luma_threshold, double ratio) {
    int total = 0, dark = 0;
    sample_luma(frame, [&](int l) {
        ++total;
        if (l < luma_threshold) ++dark;
    });
    return total > 0 && static_cast<double>(dark) >= ratio * static_cast<double>(total);
}

double mean_luma(const Frame& frame) {
    int64_t sum = 0, n = 0;
    sample_luma(frame, [&](int l) {
        sum += l;
        ++n;
    });
    return n ? static_cast<double>(sum) / static_cast<double>(n) : 0.0;
}

} // namespace dvexo::core
