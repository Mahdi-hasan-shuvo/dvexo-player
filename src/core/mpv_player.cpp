#include "core/mpv_player.h"

#include "common/log.h"
#include "common/strings.h"
#include "common/vulkan_loader.h"

#include <algorithm>
#include <cstring>
#include <format>

#include <mpv/client.h>

namespace dvexo::core {
namespace {

enum Prop : uint64_t {
    kTimePos = 1,
    kDuration,
    kPause,
    kIdle,
    kEof,
    kSpeed,
    kVolume,
    kMute,
    kDwidth,
    kDheight,
    kTitle,
    kTrackList,
    kChapterList,
    kChapter,
    kSubDelay,
    kAudioDelay,
    kAbA,
    kAbB,
    kSeeking,
    kCacheTime,
    kHwdec,
    kFps,
    kImage,
};

std::string node_str(const mpv_node& n) { return n.format == MPV_FORMAT_STRING ? n.u.string : std::string(); }
int64_t node_int(const mpv_node& n) {
    if (n.format == MPV_FORMAT_INT64) return n.u.int64;
    if (n.format == MPV_FORMAT_DOUBLE) return static_cast<int64_t>(n.u.double_);
    return 0;
}
double node_double(const mpv_node& n) {
    if (n.format == MPV_FORMAT_DOUBLE) return n.u.double_;
    if (n.format == MPV_FORMAT_INT64) return static_cast<double>(n.u.int64);
    return 0.0;
}
bool node_flag(const mpv_node& n) { return n.format == MPV_FORMAT_FLAG && n.u.flag; }

template <typename F> void for_each_map(const mpv_node& map, F&& f) {
    if (map.format != MPV_FORMAT_NODE_MAP) return;
    for (int i = 0; i < map.u.list->num; ++i) f(std::string_view(map.u.list->keys[i]), map.u.list->values[i]);
}

std::optional<double> ab_value(const mpv_event_property& p) {
    // ab-loop-a/b are "no" (string) when unset, a number otherwise.
    if (p.format == MPV_FORMAT_DOUBLE && p.data) return *static_cast<double*>(p.data);
    return std::nullopt;
}

std::string path_arg(const std::filesystem::path& p) {
    // mpv takes UTF-8 paths on Windows and handles long paths itself.
    return narrow(p.wstring());
}

} // namespace

MpvPlayer::MpvPlayer() = default;
MpvPlayer::~MpvPlayer() { destroy(); }

Status MpvPlayer::create(void* wid, const PlayerOptions& o, std::function<void()> wakeup) {
    ensure_vulkan_loader();
    mpv_ = mpv_create();
    if (!mpv_) return Error{"mpv_create failed"};

    auto opt = [this](const char* k, const std::string& v) {
        if (mpv_set_option_string(mpv_, k, v.c_str()) < 0) log::warn("mpv option {}={} rejected", k, v);
    };
    const int64_t wid_value = reinterpret_cast<intptr_t>(wid);
    mpv_set_option(mpv_, "wid", MPV_FORMAT_INT64, const_cast<int64_t*>(&wid_value));

    opt("config", "no");
    opt("load-scripts", "no");
    opt("ytdl", "no");
    opt("terminal", "no");
    opt("osc", "no");
    opt("osd-level", "0");  // our own overlay draws OSD; subtitles still render
    opt("input-default-bindings", "no");
    opt("input-vo-keyboard", "no");
    opt("input-cursor", "no");
    opt("cursor-autohide", "no");
    opt("idle", "yes");
    opt("keep-open", "yes");  // stay on the last frame; the app decides what plays next
    opt("vo", o.vo);
    if (!o.cache_dir.empty()) {
        opt("gpu-shader-cache", "yes");
        opt("gpu-shader-cache-dir", path_arg(o.cache_dir));
        opt("icc-cache-dir", path_arg(o.cache_dir));
    }
    opt("gpu-api", "d3d11");
    opt("d3d11-flip", "yes");
    opt("hwdec", o.hwdec ? "auto-safe" : "no");
    opt("volume-max", std::format("{}", o.volume_max));
    opt("volume", std::format("{}", o.volume));
    opt("audio-pitch-correction", "yes");  // scaletempo2 on speed changes
    opt("sub-auto", "fuzzy");
    opt("sub-codepage", "auto");
    opt("sub-ass-shaper", "complex");  // HarfBuzz shaping: required for Bengali conjuncts
    opt("sub-font", o.sub_font);
    if (!o.fonts_dir.empty()) opt("sub-fonts-dir", path_arg(o.fonts_dir));
    opt("embeddedfonts", "yes");
    opt("screenshot-format", "png");
    opt("hr-seek", "default");
    opt("demuxer-max-bytes", "64MiB");   // RAM budget: mpv default is 150MiB
    opt("demuxer-max-back-bytes", "16MiB");
    opt("image-display-duration", "inf");
    opt("msg-level", "all=" + o.extra_log_level);
    volume_max_ = o.volume_max;

    if (int r = mpv_initialize(mpv_); r < 0) {
        std::string err = mpv_error_string(r);
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
        return Error{"mpv_initialize: " + err};
    }

    struct Obs {
        Prop id;
        const char* name;
        mpv_format fmt;
    };
    static constexpr Obs kObs[] = {
        {kTimePos, "time-pos", MPV_FORMAT_DOUBLE},       {kDuration, "duration", MPV_FORMAT_DOUBLE},
        {kPause, "pause", MPV_FORMAT_FLAG},              {kIdle, "idle-active", MPV_FORMAT_FLAG},
        {kEof, "eof-reached", MPV_FORMAT_FLAG},          {kSpeed, "speed", MPV_FORMAT_DOUBLE},
        {kVolume, "volume", MPV_FORMAT_DOUBLE},          {kMute, "mute", MPV_FORMAT_FLAG},
        {kDwidth, "dwidth", MPV_FORMAT_INT64},           {kDheight, "dheight", MPV_FORMAT_INT64},
        {kTitle, "media-title", MPV_FORMAT_STRING},      {kTrackList, "track-list", MPV_FORMAT_NODE},
        {kChapterList, "chapter-list", MPV_FORMAT_NODE}, {kChapter, "chapter", MPV_FORMAT_INT64},
        {kSubDelay, "sub-delay", MPV_FORMAT_DOUBLE},     {kAudioDelay, "audio-delay", MPV_FORMAT_DOUBLE},
        {kAbA, "ab-loop-a", MPV_FORMAT_DOUBLE},          {kAbB, "ab-loop-b", MPV_FORMAT_DOUBLE},
        {kSeeking, "seeking", MPV_FORMAT_FLAG},          {kCacheTime, "demuxer-cache-time", MPV_FORMAT_DOUBLE},
        {kHwdec, "hwdec-current", MPV_FORMAT_STRING},    {kFps, "container-fps", MPV_FORMAT_DOUBLE},
        {kImage, "current-tracks/video/image", MPV_FORMAT_FLAG},
    };
    for (const auto& ob : kObs) mpv_observe_property(mpv_, ob.id, ob.name, ob.fmt);

    if (wakeup) {
        auto* fn = new std::function<void()>(std::move(wakeup));
        // Owned by mpv for the handle's lifetime; freed in destroy().
        mpv_set_wakeup_callback(
            mpv_, [](void* d) { (*static_cast<std::function<void()>*>(d))(); }, fn);
        wakeup_storage_ = fn;
    }
    return ok_status();
}

void MpvPlayer::destroy() {
    if (!mpv_) return;
    mpv_set_wakeup_callback(mpv_, nullptr, nullptr);
    mpv_terminate_destroy(mpv_);
    mpv_ = nullptr;
    delete static_cast<std::function<void()>*>(wakeup_storage_);
    wakeup_storage_ = nullptr;
}

uint32_t MpvPlayer::process_events() {
    uint32_t changed = kChangedNone;
    if (!mpv_) return changed;
    for (;;) {
        mpv_event* e = mpv_wait_event(mpv_, 0);
        if (!e || e->event_id == MPV_EVENT_NONE) break;
        changed |= handle_event(*e);
    }
    return changed;
}

uint32_t MpvPlayer::handle_event(const mpv_event& e) {
    switch (e.event_id) {
    case MPV_EVENT_START_FILE:
        state_.loaded = false;
        state_.eof = false;
        state_.ab_a.reset();
        state_.ab_b.reset();
        last_end_error_.clear();
        return kChangedFile;
    case MPV_EVENT_FILE_LOADED:
        state_.loaded = true;
        first_frame_pending_ = true;
        return kChangedFile;
    case MPV_EVENT_PLAYBACK_RESTART:
        if (first_frame_pending_) {
            first_frame_pending_ = false;
            return kChangedSeek | kChangedRestart | kChangedFirstFrame;
        }
        return kChangedSeek | kChangedRestart;
    case MPV_EVENT_END_FILE: {
        const auto* ef = static_cast<const mpv_event_end_file*>(e.data);
        state_.loaded = false;
        if (ef->reason == MPV_END_FILE_REASON_ERROR) {
            last_end_error_ = mpv_error_string(ef->error);
            log::warn("playback error: {}", last_end_error_);
            return kChangedFile | kChangedEnded;
        }
        return kChangedFile | (ef->reason == MPV_END_FILE_REASON_EOF ? kChangedEnded : 0u);
    }
    case MPV_EVENT_LOG_MESSAGE: {
        const auto* m = static_cast<const mpv_event_log_message*>(e.data);
        log::info("mpv[{}] {}", m->prefix, std::string_view(m->text).substr(0, std::strlen(m->text) - 1));
        return kChangedNone;
    }
    case MPV_EVENT_PROPERTY_CHANGE: break;
    default: return kChangedNone;
    }

    const auto& p = *static_cast<const mpv_event_property*>(e.data);
    const bool has = p.data != nullptr && p.format != MPV_FORMAT_NONE;
    auto dbl = [&] { return has && p.format == MPV_FORMAT_DOUBLE ? *static_cast<double*>(p.data) : 0.0; };
    auto flag = [&] { return has && p.format == MPV_FORMAT_FLAG && *static_cast<int*>(p.data) != 0; };
    auto i64 = [&] { return has && p.format == MPV_FORMAT_INT64 ? *static_cast<int64_t*>(p.data) : 0; };

    switch (static_cast<Prop>(e.reply_userdata)) {
    case kTimePos: state_.time_pos = dbl(); return kChangedTime;
    case kDuration: state_.duration = dbl(); return kChangedFile;
    case kPause: state_.paused = flag(); return kChangedPause;
    case kIdle: state_.idle = flag(); return kChangedFile;
    case kEof: {
        bool eof = flag();
        bool ended = eof && !state_.eof;
        state_.eof = eof;
        return ended ? kChangedEnded : kChangedNone;
    }
    case kSpeed: state_.speed = dbl(); return kChangedSpeed;
    case kVolume: state_.volume = dbl(); return kChangedVolume;
    case kMute: state_.mute = flag(); return kChangedVolume;
    case kDwidth: state_.video_w = static_cast<int>(i64()); return kChangedFile;
    case kDheight:
        state_.video_h = static_cast<int>(i64());
        state_.video_aspect = state_.video_h > 0 ? double(state_.video_w) / state_.video_h : 0.0;
        return kChangedFile;
    case kTitle:
        state_.title = has && p.format == MPV_FORMAT_STRING ? *static_cast<char**>(p.data) : "";
        return kChangedFile;
    case kTrackList: refresh_tracks(); return kChangedTracks | kChangedFile;
    case kChapterList: refresh_chapters(); return kChangedChapters;
    case kChapter: state_.chapter = static_cast<int>(i64()); return kChangedChapters;
    case kSubDelay: state_.sub_delay = dbl(); return kChangedSubDelay;
    case kAudioDelay: state_.audio_delay = dbl(); return kChangedSubDelay;
    case kAbA: state_.ab_a = ab_value(p); return kChangedLoop;
    case kAbB: state_.ab_b = ab_value(p); return kChangedLoop;
    case kSeeking: state_.seeking = flag(); return kChangedSeek;
    case kCacheTime: state_.cache_end = dbl(); return kChangedCache;
    case kHwdec:
        state_.hwdec_current = has && p.format == MPV_FORMAT_STRING ? *static_cast<char**>(p.data) : "";
        return kChangedNone;
    case kFps: state_.fps = dbl(); return kChangedFile;
    case kImage: state_.is_image = flag(); return kChangedFile;
    }
    return kChangedNone;
}

void MpvPlayer::refresh_tracks() {
    state_.tracks.clear();
    state_.has_video = false;
    mpv_node root{};
    if (mpv_get_property(mpv_, "track-list", MPV_FORMAT_NODE, &root) < 0) return;
    if (root.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < root.u.list->num; ++i) {
            Track t;
            std::string type;
            bool albumart = false;
            for_each_map(root.u.list->values[i], [&](std::string_view k, const mpv_node& v) {
                if (k == "id") t.id = node_int(v);
                else if (k == "type") type = node_str(v);
                else if (k == "title") t.title = node_str(v);
                else if (k == "lang") t.lang = node_str(v);
                else if (k == "codec") t.codec = node_str(v);
                else if (k == "selected") t.selected = node_flag(v);
                else if (k == "external") t.external = node_flag(v);
                else if (k == "default") t.is_default = node_flag(v);
                else if (k == "albumart") albumart = node_flag(v);
            });
            if (type == "video") t.type = TrackType::Video;
            else if (type == "audio") t.type = TrackType::Audio;
            else if (type == "sub") t.type = TrackType::Sub;
            else continue;
            if (t.type == TrackType::Video && !albumart) state_.has_video = true;
            state_.tracks.push_back(std::move(t));
        }
    }
    mpv_free_node_contents(&root);
}

void MpvPlayer::refresh_chapters() {
    state_.chapters.clear();
    mpv_node root{};
    if (mpv_get_property(mpv_, "chapter-list", MPV_FORMAT_NODE, &root) < 0) return;
    if (root.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < root.u.list->num; ++i) {
            Chapter c;
            for_each_map(root.u.list->values[i], [&](std::string_view k, const mpv_node& v) {
                if (k == "title") c.title = node_str(v);
                else if (k == "time") c.time = node_double(v);
            });
            state_.chapters.push_back(std::move(c));
        }
    }
    mpv_free_node_contents(&root);
}

void MpvPlayer::command(std::initializer_list<const char*> args) {
    if (!mpv_) return;
    std::vector<const char*> v(args);
    v.push_back(nullptr);
    mpv_command_async(mpv_, 0, v.data());
}

std::string MpvPlayer::get_string(const char* property) const {
    if (!mpv_) return {};
    char* s = mpv_get_property_string(mpv_, property);
    std::string out = s ? s : "";
    mpv_free(s);
    return out;
}

void MpvPlayer::set_string(const char* property, const char* value) {
    if (mpv_) mpv_set_property_async(mpv_, 0, property, MPV_FORMAT_STRING, &value);
}

double MpvPlayer::query_time_pos() const {
    double t = 0.0;
    if (mpv_) mpv_get_property(mpv_, "time-pos", MPV_FORMAT_DOUBLE, &t);
    return t;
}

void MpvPlayer::load(const std::filesystem::path& file, double start_seconds) {
    state_.path = file;
    state_.title = narrow(file.filename().wstring());
    state_.time_pos = start_seconds;
    state_.duration = 0.0;
    const std::string p = path_arg(file);
    if (start_seconds > 0.5) {
        const std::string opts = std::format("start={:.3f}", start_seconds);
        const char* args[] = {"loadfile", p.c_str(), "replace", "0", opts.c_str(), nullptr};
        mpv_command_async(mpv_, 0, args);
    } else {
        command({"loadfile", p.c_str(), "replace"});
    }
    set_pause(false);
}

void MpvPlayer::stop() { command({"stop"}); }

void MpvPlayer::set_pause(bool paused) {
    if (!mpv_) return;
    int f = paused ? 1 : 0;
    mpv_set_property_async(mpv_, 0, "pause", MPV_FORMAT_FLAG, &f);
    state_.paused = paused;  // optimistic; confirmed by the property event
}

void MpvPlayer::seek_relative(double seconds) {
    const std::string s = std::format("{:.3f}", seconds);
    command({"seek", s.c_str(), "relative"});
}

void MpvPlayer::seek_absolute(double seconds, bool precise) {
    const std::string s = std::format("{:.3f}", std::max(0.0, seconds));
    command({"seek", s.c_str(), precise ? "absolute+exact" : "absolute+keyframes"});
}

void MpvPlayer::frame_step(bool forward) { command({forward ? "frame-step" : "frame-back-step"}); }

void MpvPlayer::set_speed(double speed) {
    if (!mpv_) return;
    double v = std::clamp(speed, 0.1, 8.0);
    mpv_set_property_async(mpv_, 0, "speed", MPV_FORMAT_DOUBLE, &v);
}

void MpvPlayer::set_volume(double volume) {
    if (!mpv_) return;
    double v = std::clamp(volume, 0.0, volume_max_);
    mpv_set_property_async(mpv_, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void MpvPlayer::set_mute(bool mute) {
    if (!mpv_) return;
    int f = mute ? 1 : 0;
    mpv_set_property_async(mpv_, 0, "mute", MPV_FORMAT_FLAG, &f);
}

void MpvPlayer::select_track(TrackType type, int64_t id) {
    const char* prop = type == TrackType::Video ? "vid" : type == TrackType::Audio ? "aid" : "sid";
    const std::string v = id <= 0 ? "no" : std::to_string(id);
    set_string(prop, v.c_str());
}

void MpvPlayer::add_subtitle(const std::filesystem::path& file) {
    const std::string p = path_arg(file);
    command({"sub-add", p.c_str(), "select"});
}

void MpvPlayer::set_sub_delay(double seconds) {
    if (mpv_) mpv_set_property_async(mpv_, 0, "sub-delay", MPV_FORMAT_DOUBLE, &seconds);
}

void MpvPlayer::set_audio_delay(double seconds) {
    if (mpv_) mpv_set_property_async(mpv_, 0, "audio-delay", MPV_FORMAT_DOUBLE, &seconds);
}

void MpvPlayer::set_ab_loop(std::optional<double> a, std::optional<double> b) {
    const std::string sa = a ? std::format("{:.3f}", *a) : "no";
    const std::string sb = b ? std::format("{:.3f}", *b) : "no";
    set_string("ab-loop-a", sa.c_str());
    set_string("ab-loop-b", sb.c_str());
}

void MpvPlayer::set_chapter(int index) {
    if (!mpv_) return;
    int64_t v = index;
    mpv_set_property_async(mpv_, 0, "chapter", MPV_FORMAT_INT64, &v);
}

void MpvPlayer::set_loop_file(bool loop) { set_string("loop-file", loop ? "inf" : "no"); }

void MpvPlayer::screenshot_to_file(const std::filesystem::path& file, bool with_subs) {
    const std::string p = path_arg(file);
    command({"screenshot-to-file", p.c_str(), with_subs ? "subtitles" : "video"});
}

void MpvPlayer::set_hwdec(bool enabled) { set_string("hwdec", enabled ? "auto-safe" : "no"); }

void MpvPlayer::dump_cache(double start, double end, const std::filesystem::path& out) {
    const std::string s = std::format("{:.3f}", start), e = std::format("{:.3f}", end), p = path_arg(out);
    command({"dump-cache", s.c_str(), e.c_str(), p.c_str()});
}

std::optional<RawFrame> MpvPlayer::screenshot_raw(bool with_subs) {
    if (!mpv_) return std::nullopt;
    const char* args[] = {"screenshot-raw", with_subs ? "subtitles" : "video", "bgra", nullptr};
    mpv_node res{};
    if (mpv_command_ret(mpv_, args, &res) < 0) return std::nullopt;
    RawFrame f;
    const mpv_byte_array* data = nullptr;
    std::string format;
    for_each_map(res, [&](std::string_view k, const mpv_node& v) {
        if (k == "w") f.width = static_cast<int>(node_int(v));
        else if (k == "h") f.height = static_cast<int>(node_int(v));
        else if (k == "stride") f.stride = static_cast<int>(node_int(v));
        else if (k == "format") format = node_str(v);
        else if (k == "data" && v.format == MPV_FORMAT_BYTE_ARRAY) data = v.u.ba;
    });
    std::optional<RawFrame> out;
    if (data && f.width > 0 && f.height > 0 && f.stride >= f.width * 4 &&
        data->size >= static_cast<size_t>(f.stride) * f.height) {
        // Repack tightly; force alpha to 255 (bgr0 / bgra both have B,G,R first).
        f.bgra.resize(static_cast<size_t>(f.width) * f.height * 4);
        const auto* src = static_cast<const uint8_t*>(data->data);
        for (int y = 0; y < f.height; ++y) {
            const uint8_t* row = src + static_cast<size_t>(y) * f.stride;
            uint8_t* dst = f.bgra.data() + static_cast<size_t>(y) * f.width * 4;
            for (int x = 0; x < f.width; ++x) {
                dst[x * 4 + 0] = row[x * 4 + 0];
                dst[x * 4 + 1] = row[x * 4 + 1];
                dst[x * 4 + 2] = row[x * 4 + 2];
                dst[x * 4 + 3] = 255;
            }
        }
        f.stride = f.width * 4;
        out = std::move(f);
    }
    mpv_free_node_contents(&res);
    return out;
}

} // namespace dvexo::core
