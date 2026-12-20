#include "platform/dpi.h"
#include "platform/jump_list.h"
#include "platform/smtc.h"
#include "platform/taskbar.h"

#include <cstdlib>
#include <doctest/doctest.h>

#include <shobjidl.h> // THBN_CLICKED

using namespace dvexo::platform;

TEST_CASE("glyph icons are created with alpha at several sizes") {
    for (Glyph g : {Glyph::Previous, Glyph::Play, Glyph::Pause, Glyph::Next}) {
        for (int px : {16, 20, 24, 32}) {
            HICON icon = make_glyph_icon(g, px);
            REQUIRE(icon);
            ICONINFO ii{};
            REQUIRE(GetIconInfo(icon, &ii));
            BITMAP bm{};
            GetObjectW(ii.hbmColor, sizeof(bm), &bm);
            CHECK(bm.bmWidth == px);
            CHECK(bm.bmBitsPixel == 32);
            DeleteObject(ii.hbmColor);
            DeleteObject(ii.hbmMask);
            DestroyIcon(icon);
        }
    }
}

TEST_CASE("thumb button WM_COMMAND decoding") {
    CHECK(Taskbar::thumb_button_from_command(MAKEWPARAM(0xD702, THBN_CLICKED)) == ThumbButton::PlayPause);
    CHECK(Taskbar::thumb_button_from_command(MAKEWPARAM(0xD701, THBN_CLICKED)) == ThumbButton::Previous);
    CHECK_FALSE(Taskbar::thumb_button_from_command(MAKEWPARAM(0xD702, 0)).has_value());
    CHECK_FALSE(Taskbar::thumb_button_from_command(MAKEWPARAM(1, THBN_CLICKED)).has_value());
    CHECK(Taskbar::button_created_message() != 0);
}

TEST_CASE("WM_APPCOMMAND media keys") {
    auto lp = [](int cmd) { return static_cast<LPARAM>(MAKELONG(0, cmd)); };
    CHECK(media_button_from_appcommand(lp(APPCOMMAND_MEDIA_PLAY_PAUSE)) == MediaButton::PlayPause);
    CHECK(media_button_from_appcommand(lp(APPCOMMAND_MEDIA_NEXTTRACK)) == MediaButton::Next);
    CHECK(media_button_from_appcommand(lp(APPCOMMAND_MEDIA_PREVIOUSTRACK)) == MediaButton::Previous);
    CHECK(media_button_from_appcommand(lp(APPCOMMAND_MEDIA_STOP)) == MediaButton::Stop);
    CHECK_FALSE(media_button_from_appcommand(lp(APPCOMMAND_VOLUME_UP)).has_value());
}

TEST_CASE("SMTC wrapper is lazy and marshals events through handle_message") {
    MediaButton got = MediaButton::Stop;
    double seek = -1;
    // A null HWND: nothing is created until first use, so construction must be free.
    MediaControls controls(nullptr, {[&](MediaButton b) { got = b; }, [&](double s) { seek = s; }});
    CHECK_FALSE(controls.available());
    const UINT msg = MediaControls::message_id();
    REQUIRE(msg != 0);
    CHECK(controls.handle_message(msg, 1, 0)); // SystemMediaTransportControlsButton::Play == 0
    CHECK(got == MediaButton::Play);
    CHECK(controls.handle_message(msg, 2, 12'500));
    CHECK(seek == doctest::Approx(12.5));
    CHECK_FALSE(controls.handle_message(WM_USER, 1, 0));
    CHECK_FALSE(controls.available()); // handle_message never initializes WinRT
}

TEST_CASE("dpi helpers") {
    CHECK(scale_px(16, 96) == 16);
    CHECK(scale_px(16, 144) == 24);
    CHECK(window_dpi(nullptr) == 96);
    (void)reduce_motion();
    (void)high_contrast();
}

TEST_CASE("AppUserModelID can be set") {
    CHECK(set_app_user_model_id());
}

// Shows DVEXO in the Windows media flyout for a moment, so it is opt-in: DVEXO_SMTC_LIVE=1.
TEST_CASE("SMTC live smoke test on a real window" * doctest::skip([] {
              char* v = nullptr;
              size_t n = 0;
              _dupenv_s(&v, &n, "DVEXO_SMTC_LIVE");
              const bool run = v && v[0] == '1';
              std::free(v);
              return !run;
          }())) {
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"DVEXO SMTC test", WS_OVERLAPPED, 0, 0, 10, 10, nullptr,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
    REQUIRE(hwnd);
    {
        MediaControls controls(hwnd, {});
        controls.set_metadata({MediaKind::Music, L"\u0986\u09ae\u09be\u09b0 \u09b8\u09cb\u09a8\u09be\u09b0",
                               L"Artist", L"Album", L""});
        controls.set_playback(PlaybackState::Playing);
        controls.set_timeline(10, 100);
        controls.set_navigation(true, true);
        MESSAGE("SMTC available: " << controls.available());
        CHECK(controls.available());
        controls.clear();
    }
    DestroyWindow(hwnd);
}
