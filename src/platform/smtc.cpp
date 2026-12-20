#include "platform/smtc.h"

#include "common/log.h"
#include "common/strings.h"

// unknwn.h before winrt/base.h enables C++/WinRT's classic-COM interop (com_ptr<IUnknown-based>).
#include <atomic>
#include <chrono>
#include <systemmediatransportcontrolsinterop.h>
#include <unknwn.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>
#include <winrt/base.h>

namespace dvexo::platform {
namespace {

namespace wf = winrt::Windows::Foundation;
namespace wm = winrt::Windows::Media;
namespace ws = winrt::Windows::Storage;

constexpr WPARAM kEventButton = 1;
constexpr WPARAM kEventSeek = 2;

wf::TimeSpan to_timespan(double seconds) {
    if (!(seconds > 0)) seconds = 0; // also rejects NaN
    return wf::TimeSpan{static_cast<int64_t>(seconds * 10'000'000.0)};
}

std::optional<MediaButton> map_button(wm::SystemMediaTransportControlsButton b) {
    using B = wm::SystemMediaTransportControlsButton;
    switch (b) {
    case B::Play:
        return MediaButton::Play;
    case B::Pause:
        return MediaButton::Pause;
    case B::Stop:
        return MediaButton::Stop;
    case B::Next:
        return MediaButton::Next;
    case B::Previous:
        return MediaButton::Previous;
    default:
        return std::nullopt;
    }
}

} // namespace

struct MediaControls::Impl {
    wm::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token button_token{};
    winrt::event_token seek_token{};
    std::shared_ptr<std::atomic<uint64_t>> generation = std::make_shared<std::atomic<uint64_t>>(0);
};

MediaControls::MediaControls(HWND hwnd, MediaCallbacks callbacks)
    : hwnd_(hwnd), callbacks_(std::move(callbacks)) {}

MediaControls::~MediaControls() {
    if (!impl_ || !impl_->smtc) return;
    try {
        impl_->smtc.ButtonPressed(impl_->button_token);
        impl_->smtc.PlaybackPositionChangeRequested(impl_->seek_token);
        impl_->smtc.IsEnabled(false);
    } catch (...) {
        // Shutting down; nothing useful to do.
    }
}

UINT MediaControls::message_id() {
    static const UINT id = RegisterWindowMessageW(L"DvexoPlayer.SmtcEvent");
    return id;
}

bool MediaControls::available() const {
    return impl_ && impl_->smtc;
}

bool MediaControls::ensure() {
    if (tried_) return available();
    tried_ = true;
    try {
        auto interop = winrt::get_activation_factory<wm::SystemMediaTransportControls,
                                                     ISystemMediaTransportControlsInterop>();
        wm::SystemMediaTransportControls smtc{nullptr};
        winrt::check_hresult(interop->GetForWindow(hwnd_, winrt::guid_of<wm::SystemMediaTransportControls>(),
                                                   winrt::put_abi(smtc)));
        smtc.IsEnabled(true);
        smtc.IsPlayEnabled(true);
        smtc.IsPauseEnabled(true);
        smtc.IsStopEnabled(true);
        smtc.IsNextEnabled(false);
        smtc.IsPreviousEnabled(false);

        auto impl = std::make_unique<Impl>();
        const HWND hwnd = hwnd_;
        const UINT msg = message_id();
        impl->button_token = smtc.ButtonPressed(
            [hwnd, msg](const auto&, const wm::SystemMediaTransportControlsButtonPressedEventArgs& args) {
                PostMessageW(hwnd, msg, kEventButton, static_cast<LPARAM>(args.Button()));
            });
        impl->seek_token = smtc.PlaybackPositionChangeRequested(
            [hwnd, msg](const auto&, const wm::PlaybackPositionChangeRequestedEventArgs& args) {
                const auto ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(args.RequestedPlaybackPosition())
                        .count();
                PostMessageW(hwnd, msg, kEventSeek, static_cast<LPARAM>(ms));
            });
        impl->smtc = smtc;
        impl_ = std::move(impl);
        return true;
    } catch (const winrt::hresult_error& e) {
        log::warn("SMTC unavailable: 0x{:08X} {}", static_cast<uint32_t>(e.code().value),
                  narrow(e.message()));
    } catch (...) {
        log::warn("SMTC unavailable: unknown error");
    }
    return false;
}

void MediaControls::set_playback(PlaybackState state) {
    if (!ensure()) return;
    using S = wm::MediaPlaybackStatus;
    S s = S::Closed;
    switch (state) {
    case PlaybackState::Closed:
        s = S::Closed;
        break;
    case PlaybackState::Stopped:
        s = S::Stopped;
        break;
    case PlaybackState::Playing:
        s = S::Playing;
        break;
    case PlaybackState::Paused:
        s = S::Paused;
        break;
    }
    try {
        impl_->smtc.IsEnabled(true);
        impl_->smtc.PlaybackStatus(s);
    } catch (...) {
    }
}

void MediaControls::set_metadata(const MediaMetadata& meta) {
    if (!ensure()) return;
    try {
        auto updater = impl_->smtc.DisplayUpdater();
        updater.ClearAll();
        switch (meta.kind) {
        case MediaKind::Music:
            updater.Type(wm::MediaPlaybackType::Music);
            updater.MusicProperties().Title(meta.title);
            updater.MusicProperties().Artist(meta.artist);
            updater.MusicProperties().AlbumTitle(meta.album);
            break;
        case MediaKind::Image:
            updater.Type(wm::MediaPlaybackType::Image);
            updater.ImageProperties().Title(meta.title);
            updater.ImageProperties().Subtitle(meta.artist);
            break;
        case MediaKind::Video:
            updater.Type(wm::MediaPlaybackType::Video);
            updater.VideoProperties().Title(meta.title);
            updater.VideoProperties().Subtitle(meta.artist);
            break;
        }
        updater.Update();

        const uint64_t gen = ++*impl_->generation;
        if (meta.thumbnail.empty()) return;
        // Asynchronous: never block the UI thread on the storage broker. A newer set_metadata()
        // bumps the generation so a late thumbnail for an old file is dropped.
        auto op = ws::StorageFile::GetFileFromPathAsync(meta.thumbnail);
        op.Completed([updater, gen, counter = impl_->generation](const auto& async, wf::AsyncStatus status) {
            if (status != wf::AsyncStatus::Completed || counter->load() != gen) return;
            try {
                updater.Thumbnail(
                    ws::Streams::RandomAccessStreamReference::CreateFromFile(async.GetResults()));
                updater.Update();
            } catch (...) {
            }
        });
    } catch (const winrt::hresult_error& e) {
        log::warn("SMTC metadata failed: 0x{:08X}", static_cast<uint32_t>(e.code().value));
    } catch (...) {
    }
}

void MediaControls::set_timeline(double position_s, double duration_s) {
    if (!ensure()) return;
    try {
        wm::SystemMediaTransportControlsTimelineProperties tl;
        tl.StartTime(to_timespan(0));
        tl.MinSeekTime(to_timespan(0));
        tl.EndTime(to_timespan(duration_s));
        tl.MaxSeekTime(to_timespan(duration_s));
        tl.Position(to_timespan(position_s < duration_s ? position_s : duration_s));
        impl_->smtc.UpdateTimelineProperties(tl);
    } catch (...) {
    }
}

void MediaControls::set_navigation(bool can_next, bool can_previous) {
    if (!ensure()) return;
    try {
        impl_->smtc.IsNextEnabled(can_next);
        impl_->smtc.IsPreviousEnabled(can_previous);
    } catch (...) {
    }
}

void MediaControls::clear() {
    if (!available()) return;
    try {
        ++*impl_->generation;
        impl_->smtc.DisplayUpdater().ClearAll();
        impl_->smtc.DisplayUpdater().Update();
        impl_->smtc.PlaybackStatus(wm::MediaPlaybackStatus::Closed);
        impl_->smtc.IsEnabled(false);
    } catch (...) {
    }
}

bool MediaControls::handle_message(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != message_id() || msg == 0) return false;
    if (wp == kEventButton) {
        if (auto b = map_button(static_cast<wm::SystemMediaTransportControlsButton>(lp));
            b && callbacks_.on_button)
            callbacks_.on_button(*b);
    } else if (wp == kEventSeek) {
        if (callbacks_.on_seek) callbacks_.on_seek(static_cast<double>(lp) / 1000.0);
    }
    return true;
}

std::optional<MediaButton> media_button_from_appcommand(LPARAM lp) {
    switch (GET_APPCOMMAND_LPARAM(lp)) {
    case APPCOMMAND_MEDIA_PLAY_PAUSE:
        return MediaButton::PlayPause;
    case APPCOMMAND_MEDIA_PLAY:
        return MediaButton::Play;
    case APPCOMMAND_MEDIA_PAUSE:
        return MediaButton::Pause;
    case APPCOMMAND_MEDIA_STOP:
        return MediaButton::Stop;
    case APPCOMMAND_MEDIA_NEXTTRACK:
        return MediaButton::Next;
    case APPCOMMAND_MEDIA_PREVIOUSTRACK:
        return MediaButton::Previous;
    default:
        return std::nullopt;
    }
}

} // namespace dvexo::platform
