#pragma once
// SectionsView: the section navigation (Player / Duplicates / Text capture / Audio & Mini)
// and the three section pages drawn above the player. Like Overlay it is a pure view: the app
// pushes view models and maps the returned SectionEvents to work. It owns no state beyond
// hover, scroll and a cache of decoded images (thumbnails, OCR source, cover art).
//
// Layering: the page layer is opaque and sits above the player chrome but below the OSD and
// popover menus, so playback keeps running (and OSD messages still show) on every page.
#include "ui/graphics.h"
#include "ui/icons.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dvexo::ui {

enum class Section : uint8_t { Player, Duplicates, Ocr, Audio, Settings };
inline constexpr int kSectionCount = 5;
inline constexpr int kNavCount = 4;  // Settings is not in the pill: settings icon on pages, More menu, Ctrl+,

// ----- view models ------------------------------------------------------------------------

struct DupItemVm {
    std::wstring name;     // file name
    std::wstring path;     // full path (shown, wrapped)
    std::wstring meta;     // "1920×1080 · 12.1 Mbps · 295 MB · 03:15"
    std::wstring badge;    // "Keep best" / "Exact copy" / "Lower quality" / "Similar"
    std::wstring note;     // best card: why it is recommended
    std::wstring status;   // after an action: "In Recycle Bin" / error text
    int64_t thumb_key = 0; // image cache key, 0 = none
    bool best = false;
    bool removed = false;
    bool selected = false;
    bool failed = false;   // last action on this item failed (status holds the reason)
};

struct DupGroupVm {
    std::wstring title;       // "Group 1 · Same video, different quality"
    std::wstring match_label; // "Exact · 100%" / "96% similar"
    std::wstring right_label; // "Duration 00:18:42" / "2 copies · 295 MB"
    int removable = 0;        // items that are neither best nor already removed
};

struct ConfirmVm {
    std::wstring title;
    std::vector<std::wstring> lines;
    std::wstring confirm_label;
    bool destructive = true;
};

struct DupesVm {
    enum class State { Empty, Scanning, Results, Error } state = State::Empty;
    int tab = 0;  // 0 videos, 1 images
    int video_groups = 0, image_groups = 0;
    std::wstring summary;       // under the title
    double progress = -1;       // 0..1, < 0 = indeterminate
    std::wstring phase;         // "Hashing files"
    std::wstring progress_text; // "120 / 1,420 files"
    std::wstring current;       // current file
    // Groups of this tab. Thousands are possible, so texts are made only for what is on screen.
    std::vector<int> group_sizes;                    // copies per group
    std::function<DupGroupVm(int)> group;            // header of a group
    std::function<DupItemVm(int group, int)> item;   // one card
    std::wstring error;
    bool cancelled = false;     // the last scan was stopped early: results are partial
    bool busy = false;          // files are being moved to the Recycle Bin
    int selected = 0;           // selected files in this tab
    bool all_selected = false;
    std::wstring selected_text;             // "3 selected (1.2 GB)"
    int moving_done = 0, moving_total = 0;  // while busy
    std::wstring moving_name;
    std::vector<std::wstring> failures;     // path and reason, from the last clean-up
    std::optional<ConfirmVm> confirm;
};

struct OcrVm {
    bool has_image = false;
    int64_t image_key = 0;
    int img_w = 0, img_h = 0;
    std::wstring source;                 // "Frame at 01:23 · movie.mkv" / file name
    std::vector<std::wstring> lines;
    std::vector<RectF> boxes;            // image pixels
    std::optional<RectF> region;         // image pixels
    std::wstring status;                 // "en-US · Windows OCR" / "Reading…"
    std::wstring error;                  // multi-line (missing language steps)
    std::wstring languages;              // "Installed: en-US"
    bool busy = false;
    bool can_capture = false;            // a video/image is loaded in the player
};

struct AudioVm {
    bool has_media = false;
    bool has_video = false;
    bool paused = true;
    bool mute = false;
    bool shuffle = false;
    int repeat = 0;  // 0 off, 1 all, 2 one
    std::wstring title, artist, album, format;
    double time = 0, duration = 0, volume = 100, speed = 1.0;
    int64_t art_key = 0;
    std::vector<std::wstring> queue;
    int current = -1;
};

struct SettingRow {
    enum class Type { Header, Toggle, Stepper, Choice, Button, Info } type = Type::Info;
    int id = 0;
    std::wstring label, desc;
    std::wstring value;  // Stepper / Info: shown value; Button: its label
    bool on = false;     // Toggle state; Button: destructive style
    std::vector<std::wstring> options;  // Choice
    int selected = 0;
    bool enabled = true, can_down = true, can_up = true;
};

struct SettingsVm {
    std::wstring query;
    std::vector<SettingRow> rows;  // already filtered by the query
};

// ----- events -----------------------------------------------------------------------------

namespace sid {
enum : int {
    None = 0,
    Nav,  // tag = Section
    DupTabVideos, DupTabImages, DupScan, DupCancelScan, DupOpenFolder, DupRecycle, DupRecycleGroup,
    DupConfirm, DupConfirmCancel, DupPlay, DupSelect, DupSelectAll, DupDeleteSelected, DupStop, DupDismissFailures,
    OcrCapture, OcrOpenImage, OcrCopy, OcrCopyLine, OcrWhole, OcrLine,
    AudPlay, AudPrev, AudNext, AudMute, AudShuffle, AudRepeat, AudMini, AudOpen, AudQueue, AudSpeed,
    AudSeek, AudVolume, OcrImage,
    SetToggle, SetStepDown, SetStepUp, SetChoice, SetButton, SetSearchClear,  // tag = row id (Choice: packed)
};
}  // namespace sid

struct SectionEvent {
    enum class Kind { None, Click, Drag, RegionSelected } kind = Kind::None;
    int id = sid::None;
    int64_t tag = 0;     // group / item index packed as (group << 16 | item), queue index, section...
    double value = 0;    // Drag: 0..1 along a slider
    bool final = false;  // Drag: released
    RectF rect;          // Click: anchor (window DIPs); RegionSelected: image pixels
};

inline int64_t pack_item(int group, int item) { return (static_cast<int64_t>(group) << 16) | item; }
inline int group_of(int64_t tag) { return static_cast<int>(tag >> 16); }
inline int item_of(int64_t tag) { return static_cast<int>(tag & 0xFFFF); }

// ----- view -------------------------------------------------------------------------------

class SectionsView {
public:
    explicit SectionsView(Graphics& g);
    ~SectionsView();

    void resize(float w, float h);
    void set_reduce_motion(bool on) { reduce_motion_ = on; }

    void set_section(Section s);
    [[nodiscard]] Section section() const { return section_; }
    [[nodiscard]] bool on_page() const { return section_ != Section::Player; }
    // Player section: the nav follows the player chrome (auto-hides with it).
    void show_nav_in_player(bool show);
    void set_nav_enabled(bool on);  // off in fullscreen / mini player
    [[nodiscard]] float nav_left() const { return nav_enabled_ ? nav_x_ : 0.0f; }  // left edge of the pill

    void set_dupes(DupesVm vm);
    void set_ocr(const OcrVm& vm);
    void set_audio(const AudioVm& vm);
    void set_settings(const SettingsVm& vm);
    [[nodiscard]] const DupesVm& dupes() const { return dupes_; }

    // Image cache (premultiplied BGRA).
    void set_image(int64_t key, const uint8_t* bgra, int w, int h, int stride);
    [[nodiscard]] bool has_image(int64_t key) const { return images_.contains(key); }
    void clear_images(int64_t from_key, int64_t to_key);  // [from, to)
    // Drops the least recently drawn images with key >= from_key, down to `keep`; never one on screen.
    void trim_images(int64_t from_key, size_t keep);
    // Cards on screen (pack_item tags) whose thumbnail is not loaded.
    [[nodiscard]] const std::vector<int64_t>& missing_thumbs() const { return missing_thumbs_; }

    // Input in window DIPs. hit_test: true when the point belongs to the nav or a page.
    [[nodiscard]] bool hit_test(float x, float y) const;
    SectionEvent pointer_move(float x, float y);
    SectionEvent pointer_down(float x, float y);
    SectionEvent pointer_up(float x, float y);
    void pointer_leave();
    bool wheel(float x, float y, float delta);  // true if consumed (page scroll)
    bool scroll_by(float dy);
    [[nodiscard]] bool hover_clickable() const;
    [[nodiscard]] bool dragging() const { return drag_id_ != sid::None; }

private:
    struct Hit {
        RectF r;  // window DIPs
        int id;
        int64_t tag;
        bool enabled;
    };

    void draw_nav();
    void draw_page();
    void draw_dupes(ID2D1DeviceContext* dc);
    float draw_dup_groups(ID2D1DeviceContext* dc, const RectF& c, float y);  // returns the y below them
    void draw_dup_card(ID2D1DeviceContext* dc, const RectF& card, float thumb_h, const DupItemVm& it, int64_t tag);
    void draw_dup_toolbar(ID2D1DeviceContext* dc, float natural_y);  // stays under the nav while scrolling
    void draw_ocr(ID2D1DeviceContext* dc);
    void draw_audio(ID2D1DeviceContext* dc);
    void draw_settings(ID2D1DeviceContext* dc);  // settings_page.cpp
    void draw_confirm(ID2D1DeviceContext* dc, const ConfirmVm& c);

    // Widgets (record hits as they draw). Coordinates are window DIPs.
    float button(ID2D1DeviceContext* dc, float x, float y, std::wstring_view label, int id, int64_t tag,
                 int kind, bool enabled = true, std::optional<Icon> icon = std::nullopt, float min_w = 0);
    [[nodiscard]] float button_width(std::wstring_view label, bool has_icon) const;
    void icon_button(ID2D1DeviceContext* dc, const RectF& r, Icon icon, int id, int64_t tag, bool active = false,
                     bool enabled = true);
    void slider(ID2D1DeviceContext* dc, const RectF& r, double fraction, int id);
    void image_cover(ID2D1DeviceContext* dc, int64_t key, const RectF& r, bool fit);
    float text(ID2D1DeviceContext* dc, std::wstring_view s, const tokens::type::Style& st, float x, float y,
               float max_w, const tokens::Rgba& c, int max_lines = 1,
               DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    [[nodiscard]] float text_w(std::wstring_view s, const tokens::type::Style& st) const;

    [[nodiscard]] const Hit* hit_at(float x, float y) const;
    [[nodiscard]] RectF content_rect(float max_w = tokens::size::page_max_w) const;  // page column under the nav
    void apply_zoom();  // zoom_, w_ and h_ from the window size and section
    void redraw_hover_target();

    Graphics& g_;
    std::unique_ptr<Layer> nav_;
    std::unique_ptr<Layer> page_;  // created on first page visit
    float win_w_ = 0, win_h_ = 0;  // window DIPs
    float zoom_ = 1;               // pages grow with the window; the player section stays at 1
    float w_ = 0, h_ = 0;          // window size in page units (window DIPs / zoom_)
    Section section_ = Section::Player;
    bool nav_shown_player_ = true;
    bool nav_enabled_ = true;
    float nav_x_ = 0;
    bool reduce_motion_ = false;

    DupesVm dupes_;
    OcrVm ocr_;
    AudioVm audio_;
    SettingsVm settings_;

    std::vector<Hit> nav_hits_;
    std::vector<Hit> hits_;  // page hits from the last draw
    int hover_id_ = sid::None;
    int64_t hover_tag_ = 0;
    bool hover_nav_ = false;
    int press_id_ = sid::None;
    int64_t press_tag_ = 0;
    int drag_id_ = sid::None;
    RectF drag_rect_;
    double drag_value_ = 0;
    float scroll_[kSectionCount] = {};
    float content_h_ = 0;

    // OCR region drag (window DIPs) and the image's on-screen rect.
    bool region_drag_ = false;
    float rx0_ = 0, ry0_ = 0, rx1_ = 0, ry1_ = 0;
    RectF ocr_img_rect_;

    struct CachedImage {
        wil::com_ptr<ID2D1Bitmap1> bitmap;
        uint64_t drawn = 0;  // draw_serial_ of the last draw that showed it
    };
    std::map<int64_t, CachedImage> images_;
    uint64_t draw_serial_ = 0;
    std::vector<int64_t> missing_thumbs_;
};

}  // namespace dvexo::ui
