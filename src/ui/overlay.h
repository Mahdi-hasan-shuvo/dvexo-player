#pragma once
// Overlay: the player chrome drawn above the video (top bar, control bar, OSD badge,
// popover menus, empty state, seek preview). Pure view: it renders a ViewModel and turns
// pointer input into UiEvents. It owns no playback state.
#include "ui/graphics.h"
#include "ui/icons.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dvexo::ui {

enum class ButtonId : uint8_t {
    None, PlayPause, Prev, Next, Mute, Speed, Subtitles, Audio, Playlist, More, Fullscreen, Pin, Open, Capture,
    ZoomIn, ZoomOut, Fit, Rotate, Info  // image viewer
};

struct MenuItem {
    std::wstring label;
    std::wstring detail;  // right-aligned hint (e.g. shortcut), muted
    bool checked = false;
    bool enabled = true;
    bool separator_before = false;
    int64_t tag = 0;   // opaque value for the app
    bool info = false; // read-only content row (e.g. recognized text): full-contrast, not pickable
};

struct Menu {
    int id = 0;  // app-defined
    std::wstring title;
    std::vector<MenuItem> items;
    float width = 0;  // 0 = tokens::size::popover_w
    float detail_w = 80;
};

struct ViewModel {
    bool has_media = false;
    bool is_audio_only = false;
    bool is_image = false;      // image viewer: picture controls instead of the seek bar and volume
    std::wstring image_info;    // "3 / 12 \u00B7 4000\u00D73000 \u00B7 45%"
    bool image_fit = true;
    std::wstring title;
    double time = 0, duration = 0, cache_end = 0;
    bool paused = true;
    double volume = 100;  // 0..200
    bool mute = false;
    double speed = 1.0;
    bool fullscreen = false;
    bool always_on_top = false;
    bool has_subs = false;
    bool has_multiple_audio = false;
    bool has_playlist = false;
    bool show_remaining = false;
    std::optional<double> ab_a, ab_b;
    std::vector<double> chapter_marks;  // seconds
    std::vector<double> bookmark_marks;
    std::optional<double> mark_in, mark_out;
    std::wstring empty_hint_primary = L"Open a file to start";
    std::wstring empty_hint_secondary = L"Drop media here, or press Ctrl+O";
};

struct UiEvent {
    enum class Kind {
        None, Button, SeekTo, SeekPreview, SeekPreviewEnd, Volume, MenuPick, MenuDismiss, RegionSelected,
        RegionCancelled
    } kind = Kind::None;
    ButtonId button = ButtonId::None;
    double value = 0;  // seconds for seeks, 0..200 for volume
    int menu_id = 0;
    int64_t tag = 0;
    RectF anchor;  // button rect, for anchoring menus
    bool final = false;  // SeekTo: pointer released (do a precise seek)
};

class Overlay {
public:
    explicit Overlay(Graphics& g);
    ~Overlay();

    void resize(float w, float h);  // client size in DIPs
    void set_model(const ViewModel& vm);  // redraws only what changed
    void set_reduce_motion(bool on) { reduce_motion_ = on; }
    void set_title_limit(float right_edge);  // the title ends before this x (section navigation); 0 = none

    // Chrome (top + bottom bars) visibility; animated unless reduce-motion.
    void show_chrome(bool show);
    [[nodiscard]] bool chrome_visible() const { return chrome_shown_; }

    // Transient centered badge (speed, volume, seek...). Hide is driven by tick().
    void flash_osd(const std::wstring& text, const std::wstring& caption = {});
    // Popover menu anchored to a rect (in DIPs). Only one at a time.
    void open_menu(const Menu& menu, const RectF& anchor);
    void close_menu();
    [[nodiscard]] bool menu_open() const { return menu_.has_value(); }
    bool menu_wheel(float delta);  // scrolls a menu taller than the window; true while a menu is open
    void set_preview_image(const uint8_t* bgra, int w, int h, int stride);  // thumbnail for hover time

    // Region selection over `area` (the video rectangle, DIPs). Ends with RegionSelected (anchor =
    // chosen rect; whole area on Enter/double-click) or RegionCancelled (Esc / click outside).
    void begin_region_select(const RectF& area, const std::wstring& hint);
    [[nodiscard]] bool selecting() const { return selecting_; }
    UiEvent region_key(unsigned vk);  // Enter / Esc while selecting

    // Input (DIPs). Returns what happened; the app maps it to actions.
    UiEvent pointer_move(float x, float y);
    UiEvent pointer_down(float x, float y);
    UiEvent pointer_up(float x, float y);
    void pointer_leave();
    UiEvent wheel_over_volume(float x, float y, float delta);  // returns Volume event if over slider
    [[nodiscard]] bool hit_chrome(float x, float y) const;     // pointer over interactive chrome
    [[nodiscard]] bool is_dragging() const { return drag_ != Drag::None; }

    // Call from a timer: drives the OSD hold timer. Returns true while it still needs ticks.
    bool tick(int64_t now_ms);

private:
    enum class Drag { None, Seek, Volume };
    struct Button {
        ButtonId id;
        RectF rect;  // in bottom/top layer coordinates
        bool top = false;
    };

    void layout();
    void draw_top();
    void draw_bottom();
    void draw_seek_bar(ID2D1DeviceContext* dc);
    void draw_volume_and_time(ID2D1DeviceContext* dc);
    void draw_osd();
    void draw_menu();
    void draw_empty();
    void draw_preview();
    void draw_select();
    [[nodiscard]] RectF seek_rect() const;   // in window coordinates
    [[nodiscard]] RectF volume_rect() const; // in window coordinates
    [[nodiscard]] double seek_time_at(float x) const;
    [[nodiscard]] double volume_at(float x) const;
    [[nodiscard]] const Button* button_at(float x, float y) const;
    [[nodiscard]] Icon icon_for(ButtonId id) const;
    [[nodiscard]] RectF to_window(const Button& b) const;
    [[nodiscard]] int menu_row_at(float x, float y) const;

    Graphics& g_;
    std::unique_ptr<Layer> top_, bottom_, osd_, menu_layer_, empty_, preview_, select_;
    bool selecting_ = false;
    bool select_drag_ = false;
    RectF select_area_;
    float sel_x0_ = 0, sel_y0_ = 0, sel_x1_ = 0, sel_y1_ = 0;
    std::wstring select_hint_;
    float w_ = 0, h_ = 0;
    ViewModel vm_;
    bool chrome_shown_ = true;
    bool compact_ = false;  // narrow layout (mini player)
    bool reduce_motion_ = false;
    std::vector<Button> buttons_;
    float image_text_x_ = 0;
    float title_limit_ = 0;
    ButtonId hover_ = ButtonId::None;
    ButtonId pressed_ = ButtonId::None;
    bool seek_hover_ = false;
    float seek_hover_x_ = 0;
    Drag drag_ = Drag::None;
    std::wstring osd_text_, osd_caption_;
    int64_t osd_until_ = 0;
    bool osd_shown_ = false;
    std::optional<Menu> menu_;
    RectF menu_rect_;
    int menu_hover_ = -1;
    float menu_scroll_ = 0, menu_content_h_ = 0;
    wil::com_ptr<ID2D1Bitmap1> preview_bmp_;
    int preview_w_ = 0, preview_h_ = 0;
};

// "1:02:03" / "02:03" formatting with an optional leading "-".
std::wstring format_time(double seconds, bool force_hours = false);
std::wstring format_speed(double speed);  // "1.25×"

} // namespace dvexo::ui
