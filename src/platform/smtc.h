#pragma once
// System Media Transport Controls (the Windows media flyout, lock screen, Bluetooth headset keys)
// for a desktop HWND, plus a WM_APPCOMMAND media-key decoder.
//
// Nothing WinRT is touched until the first call that needs it (lazy, to keep startup cheap): call
// set_playback()/set_metadata() when the first file opens.
//
// Threading: create and use MediaControls on the UI thread (COM must already be initialized there,
// STA is fine). SMTC raises button events on a worker thread; they are posted to the window as
// message_id() and turned into callbacks inside handle_message(), so callbacks always run on the UI
// thread. Put this at the top of the window procedure:
//     if (controls.handle_message(msg, wp, lp)) return 0;
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <windows.h>

namespace dvexo::platform {

enum class MediaButton { Play, Pause, PlayPause, Stop, Next, Previous };

enum class PlaybackState { Closed, Stopped, Playing, Paused };

enum class MediaKind { Video, Music, Image };

struct MediaMetadata {
    MediaKind kind = MediaKind::Video;
    std::wstring title;
    std::wstring artist;    // music: artist; video: optional subtitle line
    std::wstring album;     // music only
    std::wstring thumbnail; // optional absolute path to a JPEG/PNG (cover art, frame grab)
};

struct MediaCallbacks {
    std::function<void(MediaButton)> on_button;
    std::function<void(double seconds)> on_seek; // user dragged the timeline in the flyout
};

class MediaControls {
public:
    MediaControls(HWND hwnd, MediaCallbacks callbacks);
    ~MediaControls();
    MediaControls(const MediaControls&) = delete;
    MediaControls& operator=(const MediaControls&) = delete;

    void set_playback(PlaybackState state);
    void set_metadata(const MediaMetadata& meta);
    // Position and duration in seconds. Call about once a second while playing and after seeks;
    // Windows interpolates in between.
    void set_timeline(double position_s, double duration_s);
    void set_navigation(bool can_next, bool can_previous);
    // Hide from the flyout (e.g. playlist finished, player closed).
    void clear();

    // True when SMTC is up (false on failure, e.g. Windows N without Media Feature Pack).
    [[nodiscard]] bool available() const;

    // Registered window message used to marshal SMTC events to the UI thread.
    static UINT message_id();
    bool handle_message(UINT msg, WPARAM wp, LPARAM lp);

private:
    struct Impl;
    bool ensure();
    HWND hwnd_;
    MediaCallbacks callbacks_;
    std::unique_ptr<Impl> impl_;
    bool tried_ = false;
};

// Decodes WM_APPCOMMAND media keys (keyboards without SMTC routing, remotes). Returns nullopt for
// other commands so the caller can pass them to DefWindowProc.
std::optional<MediaButton> media_button_from_appcommand(LPARAM lp);

} // namespace dvexo::platform
