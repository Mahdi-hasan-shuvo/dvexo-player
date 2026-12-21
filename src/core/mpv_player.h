#pragma once
// MpvPlayer: thin, UI-thread-owned wrapper around a libmpv handle.
//
// Threading: mpv calls `wakeup` from its own threads. The owner must then call
// process_events() on the UI thread, which drains mpv's queue, updates state(), and
// reports which fields changed. Every other method is UI-thread only.
#include "common/result.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

struct mpv_handle;
struct mpv_event;
struct mpv_node;

namespace dvexo::core {

enum class TrackType { Video, Audio, Sub };

struct Track {
    int64_t id = 0;
    TrackType type = TrackType::Video;
    std::string title;
    std::string lang;
    std::string codec;
    bool selected = false;
    bool external = false;
    bool is_default = false;
};

struct Chapter {
    std::string title;
    double time = 0.0;
};

struct PlaybackState {
    std::filesystem::path path;
    std::string title;  // media-title (UTF-8)
    double duration = 0.0;
    double time_pos = 0.0;
    double cache_end = 0.0;  // demuxer-cache-time (absolute seconds), buffered-ahead indicator
    bool loaded = false;     // a file is open and decoding
    bool paused = true;
    bool idle = true;
    bool eof = false;  // reached end (keep-open)
    bool seeking = false;
    double speed = 1.0;
    double volume = 100.0;  // 0..200
    bool mute = false;
    int video_w = 0, video_h = 0;
    double video_aspect = 0.0;
    double fps = 0.0;
    bool has_video = false;
    bool is_image = false;
    double sub_delay = 0.0;
    double audio_delay = 0.0;
    std::optional<double> ab_a, ab_b;
    std::vector<Track> tracks;
    std::vector<Chapter> chapters;
    int chapter = -1;
    std::string hwdec_current;  // "" or "no" when software
};

// Bitmask of PlaybackState groups that changed in process_events().
enum Changed : uint32_t {
    kChangedNone = 0,
    kChangedTime = 1u << 0,
    kChangedPause = 1u << 1,
    kChangedFile = 1u << 2,      // loaded / unloaded / title / duration / video params
    kChangedSpeed = 1u << 3,
    kChangedVolume = 1u << 4,
    kChangedTracks = 1u << 5,
    kChangedChapters = 1u << 6,
    kChangedLoop = 1u << 7,
    kChangedEnded = 1u << 8,      // playback reached its end (or failed); see last_end_error()
    kChangedSubDelay = 1u << 9,
    kChangedSeek = 1u << 10,
    kChangedCache = 1u << 11,
    kChangedFirstFrame = 1u << 12,  // first video frame displayed for the current file
    kChangedRestart = 1u << 13,     // playback (re)started after a load or seek: frame is on screen
};

struct RawFrame {
    int width = 0, height = 0, stride = 0;
    std::vector<uint8_t> bgra;  // top-down, alpha 255
};

struct PlayerOptions {
    bool hwdec = true;
    double volume = 100.0;
    double volume_max = 200.0;
    std::filesystem::path fonts_dir;  // bundled fonts for libass (Bangla subtitles)
    std::filesystem::path cache_dir;  // GPU shader cache (saves shader compiles on every launch)
    std::string vo = "gpu-next,gpu";
    std::string sub_font = "Inter";
    std::string extra_log_level = "warn";
};

class MpvPlayer {
public:
    MpvPlayer();
    ~MpvPlayer();
    MpvPlayer(const MpvPlayer&) = delete;
    MpvPlayer& operator=(const MpvPlayer&) = delete;

    // Creates the mpv core rendering into `wid` (a child HWND). `wakeup` runs on an mpv thread.
    Status create(void* wid, const PlayerOptions& options, std::function<void()> wakeup);
    void destroy();
    bool valid() const { return mpv_ != nullptr; }

    uint32_t process_events();  // returns Changed mask
    const PlaybackState& state() const { return state_; }
    const std::string& last_end_error() const { return last_end_error_; }

    void load(const std::filesystem::path& file, double start_seconds = 0.0);
    void stop();
    void set_pause(bool paused);
    void toggle_pause() { set_pause(!state_.paused); }
    void seek_relative(double seconds);
    void seek_absolute(double seconds, bool precise);
    void frame_step(bool forward);
    void set_speed(double speed);   // clamped 0.1..8
    void set_volume(double volume); // clamped 0..max
    void set_mute(bool mute);
    void select_track(TrackType type, int64_t id);  // id 0 = off (audio/sub)
    void add_subtitle(const std::filesystem::path& file);
    void set_sub_delay(double seconds);
    void set_audio_delay(double seconds);
    void set_ab_loop(std::optional<double> a, std::optional<double> b);
    void set_chapter(int index);
    void set_loop_file(bool loop);
    void screenshot_to_file(const std::filesystem::path& file, bool with_subs);
    void set_hwdec(bool enabled);
    void dump_cache(double start, double end, const std::filesystem::path& out);  // lossless clip
    // Current frame at full source resolution (synchronous, a few ms). For OCR and frame export.
    std::optional<RawFrame> screenshot_raw(bool with_subs);

    // Raw escape hatches (UTF-8).
    void command(std::initializer_list<const char*> args);
    std::string get_string(const char* property) const;
    void set_string(const char* property, const char* value);

    // Accurate playback position (fresh read, not cached).
    double query_time_pos() const;

private:
    uint32_t handle_event(const mpv_event& e);
    void set_tracks(const mpv_node& root);
    void set_chapters(const mpv_node& root);

    mpv_handle* mpv_ = nullptr;
    PlaybackState state_;
    std::string last_end_error_;
    double volume_max_ = 200.0;
    bool first_frame_pending_ = false;
    void* wakeup_storage_ = nullptr;  // heap std::function handed to mpv
};

} // namespace dvexo::core
