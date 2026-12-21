#include "core/settings.h"

#include <doctest/doctest.h>

#include <fstream>

#include <windows.h>

using namespace dvexo::core;

TEST_CASE("settings defaults on garbage") {
    auto s = SettingsStore::from_json("{not json");
    CHECK(s.volume == 100.0);
}

TEST_CASE("settings roundtrip keeps unknown keys") {
    Settings s;
    s.volume = 150;
    s.wheel = WheelAction::Seek;
    s.window = {10, 20, 800, 600, true};
    s.seek_previews = false;
    s.sub_size = 60;
    auto text = SettingsStore::to_json(s, R"({"future_key": 7})");
    CHECK(text.find("future_key") != std::string::npos);
    auto back = SettingsStore::from_json(text);
    CHECK(back.volume == 150);
    CHECK(back.wheel == WheelAction::Seek);
    CHECK(back.window.maximized);
    CHECK(!back.seek_previews);
    CHECK(back.sub_size == 60);
    CHECK(back.window.w == 800);
}

TEST_CASE("settings migration v1 -> v2 and sanitizing") {
    auto s = SettingsStore::from_json(R"({"schema":1, "seek_step": 7, "volume": 999, "speed": "fast", "sub_size": -4})");
    CHECK(s.sub_size == 46);
    CHECK(s.seek_previews);
    CHECK(s.seek_small_s == 7);
    CHECK(s.volume == 100);
    CHECK(s.speed == 1.0);
}

TEST_CASE("settings save is atomic and corrupt file falls back") {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    auto file = std::filesystem::path(tmp) / L"dvexo_settings_test" / L"settings.json";
    std::filesystem::remove_all(file.parent_path());
    SettingsStore st(file);
    Settings s;
    s.speed = 1.5;
    s.remember_speed = true;
    CHECK(st.save(s));
    CHECK(SettingsStore(file).load().speed == 1.5);
    std::ofstream(file, std::ios::trunc) << "{{{";
    CHECK(SettingsStore(file).load().speed == 1.0);
    CHECK(std::filesystem::exists(file.wstring() + L".bak"));
    std::filesystem::remove_all(file.parent_path());
}
