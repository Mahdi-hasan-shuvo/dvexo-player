#include "core/settings.h"

#include "common/log.h"

#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>
#include <windows.h>

namespace dvexo::core {
using nlohmann::json;
namespace {

template <typename T> void get(const json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it == j.end()) return;
    try {
        out = it->get<T>();
    } catch (const json::exception&) {
        // wrong type: keep default
    }
}

json migrate(json j) {
    int schema = j.value("schema", 1);
    if (schema < 2) {
        // v1 stored seek steps as a single "seek_step" integer.
        if (j.contains("seek_step") && j["seek_step"].is_number()) j["seek_small_s"] = j["seek_step"];
        j.erase("seek_step");
    }
    j["schema"] = Settings::kSchema;
    return j;
}

} // namespace

SettingsStore::SettingsStore(std::filesystem::path file) : file_(std::move(file)) {}

Settings SettingsStore::from_json(const std::string& text) {
    Settings s;
    json j = json::parse(text, nullptr, /*allow_exceptions=*/false, /*ignore_comments=*/true);
    if (!j.is_object()) return s;
    j = migrate(std::move(j));
    get(j, "volume", s.volume);
    get(j, "remember_volume", s.remember_volume);
    get(j, "speed", s.speed);
    get(j, "remember_speed", s.remember_speed);
    get(j, "hwdec", s.hwdec);
    get(j, "resume_playback", s.resume_playback);
    get(j, "autoplay_next", s.autoplay_next);
    get(j, "seek_small_s", s.seek_small_s);
    get(j, "seek_large_s", s.seek_large_s);
    std::string wheel;
    get(j, "wheel", wheel);
    if (wheel == "seek") s.wheel = WheelAction::Seek;
    get(j, "double_click_seek_zones", s.double_click_seek_zones);
    get(j, "sub_auto_load", s.sub_auto_load);
    get(j, "sub_font", s.sub_font);
    get(j, "sub_size", s.sub_size);
    get(j, "always_on_top", s.always_on_top);
    get(j, "preview_cache_mb", s.preview_cache_mb);
    get(j, "seek_previews", s.seek_previews);
    get(j, "language", s.language);
    get(j, "show_remaining_time", s.show_remaining_time);
    if (auto w = j.find("window"); w != j.end() && w->is_object()) {
        get(*w, "x", s.window.x);
        get(*w, "y", s.window.y);
        get(*w, "w", s.window.w);
        get(*w, "h", s.window.h);
        get(*w, "maximized", s.window.maximized);
    }
    // Sanitize.
    if (s.volume < 0 || s.volume > 200) s.volume = 100;
    if (s.speed < 0.1 || s.speed > 8) s.speed = 1.0;
    if (s.seek_small_s <= 0 || s.seek_small_s > 600) s.seek_small_s = 5;
    if (s.seek_large_s <= 0 || s.seek_large_s > 3600) s.seek_large_s = 10;
    if (s.preview_cache_mb < 16 || s.preview_cache_mb > 16384) s.preview_cache_mb = 200;
    if (s.sub_size < 10 || s.sub_size > 200) s.sub_size = 46;
    return s;
}

std::string SettingsStore::to_json(const Settings& s, const std::string& previous_text) {
    json j = json::parse(previous_text, nullptr, false, true);
    if (!j.is_object()) j = json::object();  // keep unknown keys written by newer versions
    j["schema"] = Settings::kSchema;
    j["volume"] = s.volume;
    j["remember_volume"] = s.remember_volume;
    j["speed"] = s.speed;
    j["remember_speed"] = s.remember_speed;
    j["hwdec"] = s.hwdec;
    j["resume_playback"] = s.resume_playback;
    j["autoplay_next"] = s.autoplay_next;
    j["seek_small_s"] = s.seek_small_s;
    j["seek_large_s"] = s.seek_large_s;
    j["wheel"] = s.wheel == WheelAction::Seek ? "seek" : "volume";
    j["double_click_seek_zones"] = s.double_click_seek_zones;
    j["sub_auto_load"] = s.sub_auto_load;
    j["sub_font"] = s.sub_font;
    j["sub_size"] = s.sub_size;
    j["always_on_top"] = s.always_on_top;
    j["preview_cache_mb"] = s.preview_cache_mb;
    j["seek_previews"] = s.seek_previews;
    j["language"] = s.language;
    j["show_remaining_time"] = s.show_remaining_time;
    j["window"] = {{"x", s.window.x}, {"y", s.window.y}, {"w", s.window.w}, {"h", s.window.h},
                   {"maximized", s.window.maximized}};
    return j.dump(2);
}

Settings SettingsStore::load() {
    std::ifstream in(file_, std::ios::binary);
    if (!in) return Settings{};
    std::stringstream ss;
    ss << in.rdbuf();
    last_text_ = ss.str();
    if (!json::accept(last_text_, true)) {
        log::warn("settings.json is not valid JSON; using defaults (kept as .bak)");
        std::error_code ec;
        std::filesystem::copy_file(file_, file_.wstring() + L".bak",
                                   std::filesystem::copy_options::overwrite_existing, ec);
        last_text_.clear();
        return Settings{};
    }
    return from_json(last_text_);
}

bool SettingsStore::save(const Settings& s) {
    std::string text = to_json(s, last_text_);
    if (text == last_text_) return true;
    std::error_code ec;
    std::filesystem::create_directories(file_.parent_path(), ec);
    auto tmp = file_.wstring() + L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        if (!out.flush()) return false;
    }
    if (!MoveFileExW(tmp.c_str(), file_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    last_text_ = std::move(text);
    return true;
}

} // namespace dvexo::core
