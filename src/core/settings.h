#pragma once
// User settings, stored as JSON in paths::settings_dir()/settings.json.
// Unknown keys are preserved, missing keys take defaults, and `schema` drives migration.
#include <filesystem>
#include <string>

namespace dvexo::core {

struct WindowPlacement {
    int x = 0, y = 0, w = 0, h = 0;  // 0 size = let the app choose
    bool maximized = false;
};

enum class WheelAction { Volume, Seek };

struct Settings {
    static constexpr int kSchema = 2;

    // Playback
    double volume = 100.0;
    bool remember_volume = true;
    double speed = 1.0;
    bool remember_speed = false;  // speed resets to 1.0 for each new file by default
    bool hwdec = true;
    bool resume_playback = true;
    bool autoplay_next = true;
    double seek_small_s = 5.0;
    double seek_large_s = 10.0;
    WheelAction wheel = WheelAction::Volume;
    bool double_click_seek_zones = true;  // double-click left/right third = seek, middle = fullscreen

    // Subtitles
    bool sub_auto_load = true;
    std::string sub_font = "Inter";
    int sub_size = 46;  // mpv sub-font-size (scaled to 720p)

    // Window
    WindowPlacement window;
    bool always_on_top = false;

    // Cache
    int preview_cache_mb = 200;
    bool seek_previews = true;  // frame preview while hovering the seek bar

    // UI
    std::string language = "en";
    bool show_remaining_time = false;
};

class SettingsStore {
public:
    explicit SettingsStore(std::filesystem::path file);
    Settings load();            // never throws; corrupt file → defaults (and a .bak copy is kept)
    bool save(const Settings&); // atomic (write temp + rename)
    const std::filesystem::path& file() const { return file_; }

    // Exposed for tests: JSON text <-> Settings including migration from older schemas.
    static Settings from_json(const std::string& text);
    static std::string to_json(const Settings& s, const std::string& previous_text = {});

private:
    std::filesystem::path file_;
    std::string last_text_;
};

} // namespace dvexo::core
