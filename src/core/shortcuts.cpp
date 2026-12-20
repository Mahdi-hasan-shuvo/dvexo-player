#include "core/shortcuts.h"

#include <algorithm>
#include <array>
#include <cctype>

#include <nlohmann/json.hpp>
#include <windows.h>

namespace dvexo::core {
namespace {

constexpr std::array<std::string_view, static_cast<size_t>(Action::kCount)> kNames = {
    "none", "play_pause", "stop", "seek_forward", "seek_back", "seek_forward_large", "seek_back_large",
    "frame_next", "frame_prev", "speed_up", "speed_down", "speed_reset",
    "volume_up", "volume_down", "mute", "fullscreen", "exit_fullscreen", "always_on_top", "mini_player",
    "next", "previous", "open_file", "open_folder", "cycle_audio", "cycle_subtitle", "sub_delay_plus",
    "sub_delay_minus", "ab_loop", "chapter_next", "chapter_prev", "screenshot", "screenshot_no_subs",
    "media_info", "capture_text", "copy_subtitle", "mark_in", "mark_out", "export_clip", "add_bookmark",
    "playlist", "duplicates", "settings", "toggle_shuffle", "cycle_repeat", "quit",
};

struct NamedKey {
    std::string_view name;
    uint16_t vk;
};
constexpr NamedKey kKeys[] = {
    {"Space", VK_SPACE}, {"Enter", VK_RETURN}, {"Esc", VK_ESCAPE}, {"Tab", VK_TAB},
    {"Backspace", VK_BACK}, {"Delete", VK_DELETE}, {"Insert", VK_INSERT}, {"Home", VK_HOME},
    {"End", VK_END}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}, {"Left", VK_LEFT},
    {"Right", VK_RIGHT}, {"Up", VK_UP}, {"Down", VK_DOWN}, {"[", VK_OEM_4}, {"]", VK_OEM_6},
    {"\\", VK_OEM_5}, {",", VK_OEM_COMMA}, {".", VK_OEM_PERIOD}, {"-", VK_OEM_MINUS},
    {"=", VK_OEM_PLUS}, {";", VK_OEM_1}, {"/", VK_OEM_2}, {"`", VK_OEM_3}, {"'", VK_OEM_7},
    {"MediaPlayPause", VK_MEDIA_PLAY_PAUSE}, {"MediaNext", VK_MEDIA_NEXT_TRACK},
    {"MediaPrev", VK_MEDIA_PREV_TRACK}, {"MediaStop", VK_MEDIA_STOP},
    {"VolumeMute", VK_VOLUME_MUTE},
};

bool ieq(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(x) == std::tolower(y); });
}

KeyChord k(uint16_t vk, bool ctrl = false, bool shift = false, bool alt = false) { return {vk, ctrl, shift, alt}; }

} // namespace

std::string_view action_name(Action a) {
    auto i = static_cast<size_t>(a);
    return i < kNames.size() ? kNames[i] : "none";
}

std::optional<Action> action_from_name(std::string_view name) {
    for (size_t i = 1; i < kNames.size(); ++i)
        if (kNames[i] == name) return static_cast<Action>(i);
    return std::nullopt;
}

std::optional<KeyChord> parse_chord(std::string_view text) {
    KeyChord c;
    while (true) {
        auto plus = text.find('+');
        if (plus == std::string_view::npos || plus == text.size() - 1) break;  // "Ctrl++" ends with '+' key
        auto mod = text.substr(0, plus);
        if (ieq(mod, "Ctrl")) c.ctrl = true;
        else if (ieq(mod, "Shift")) c.shift = true;
        else if (ieq(mod, "Alt")) c.alt = true;
        else return std::nullopt;
        text.remove_prefix(plus + 1);
    }
    if (text.empty()) return std::nullopt;
    for (const auto& nk : kKeys)
        if (ieq(nk.name, text)) {
            c.vk = nk.vk;
            return c;
        }
    if (text.size() == 1 && std::isalnum(static_cast<unsigned char>(text[0]))) {
        c.vk = static_cast<uint16_t>(std::toupper(static_cast<unsigned char>(text[0])));
        return c;
    }
    if ((text[0] == 'F' || text[0] == 'f') && text.size() <= 3) {
        int n = 0;
        for (char ch : text.substr(1)) {
            if (!std::isdigit(static_cast<unsigned char>(ch))) return std::nullopt;
            n = n * 10 + (ch - '0');
        }
        if (n >= 1 && n <= 24) {
            c.vk = static_cast<uint16_t>(VK_F1 + n - 1);
            return c;
        }
    }
    return std::nullopt;
}

std::string format_chord(const KeyChord& c) {
    std::string s;
    if (c.ctrl) s += "Ctrl+";
    if (c.shift) s += "Shift+";
    if (c.alt) s += "Alt+";
    for (const auto& nk : kKeys)
        if (nk.vk == c.vk) return s + std::string(nk.name);
    if ((c.vk >= '0' && c.vk <= '9') || (c.vk >= 'A' && c.vk <= 'Z')) return s + static_cast<char>(c.vk);
    if (c.vk >= VK_F1 && c.vk <= VK_F24) return s + "F" + std::to_string(c.vk - VK_F1 + 1);
    return s + "VK" + std::to_string(c.vk);
}

ShortcutMap ShortcutMap::defaults() {
    ShortcutMap m;
    auto b = [&m](Action a, std::initializer_list<KeyChord> cs) {
        for (const auto& c : cs) m.entries_.push_back({c, a});
    };
    b(Action::PlayPause, {k(VK_SPACE), k(VK_MEDIA_PLAY_PAUSE), k('K')});
    b(Action::Stop, {k(VK_MEDIA_STOP)});
    b(Action::SeekForward, {k(VK_RIGHT)});
    b(Action::SeekBack, {k(VK_LEFT)});
    b(Action::SeekForwardLarge, {k(VK_RIGHT, true), k('L')});
    b(Action::SeekBackLarge, {k(VK_LEFT, true), k('J')});
    b(Action::FrameNext, {k(VK_OEM_PERIOD)});
    b(Action::FramePrev, {k(VK_OEM_COMMA)});
    b(Action::SpeedUp, {k(VK_OEM_6)});
    b(Action::SpeedDown, {k(VK_OEM_4)});
    b(Action::SpeedReset, {k(VK_OEM_5)});
    b(Action::VolumeUp, {k(VK_UP)});
    b(Action::VolumeDown, {k(VK_DOWN)});
    b(Action::Mute, {k('M')});
    b(Action::Fullscreen, {k('F'), k(VK_RETURN, false, false, true), k(VK_F11)});
    b(Action::ExitFullscreen, {k(VK_ESCAPE)});
    b(Action::AlwaysOnTop, {k('T', true)});
    b(Action::MiniPlayer, {k('M', true)});
    b(Action::Next, {k(VK_NEXT), k(VK_MEDIA_NEXT_TRACK), k('N', false, true)});
    b(Action::Previous, {k(VK_PRIOR), k(VK_MEDIA_PREV_TRACK), k('P', false, true)});
    b(Action::OpenFile, {k('O', true)});
    b(Action::OpenFolder, {k('O', true, true)});
    b(Action::CycleAudio, {k('A')});
    b(Action::CycleSubtitle, {k('S')});
    b(Action::SubDelayPlus, {k('X')});
    b(Action::SubDelayMinus, {k('Z')});
    b(Action::AbLoop, {k('B')});
    b(Action::ChapterNext, {k(VK_NEXT, true)});
    b(Action::ChapterPrev, {k(VK_PRIOR, true)});
    b(Action::Screenshot, {k('S', true)});
    b(Action::ScreenshotNoSubs, {k('S', true, true)});
    b(Action::MediaInfo, {k('I')});
    b(Action::CaptureText, {k('E', true)});
    b(Action::CopySubtitle, {k('C', true, true)});
    b(Action::MarkIn, {k(VK_OEM_4, true)});
    b(Action::MarkOut, {k(VK_OEM_6, true)});
    b(Action::ExportClip, {k('E', true, true)});
    b(Action::AddBookmark, {k('D', true)});
    b(Action::Playlist, {k('L', true)});
    b(Action::Duplicates, {k('U', true, true)});
    b(Action::Settings, {k(VK_OEM_COMMA, true)});
    b(Action::ToggleShuffle, {k('H', true)});
    b(Action::CycleRepeat, {k('R', true)});
    b(Action::Quit, {k('Q', true), k('W', true)});
    return m;
}

Action ShortcutMap::lookup(const KeyChord& c) const {
    for (const auto& e : entries_)
        if (e.chord == c) return e.action;
    return Action::None;
}

std::vector<KeyChord> ShortcutMap::chords(Action a) const {
    std::vector<KeyChord> out;
    for (const auto& e : entries_)
        if (e.action == a) out.push_back(e.chord);
    return out;
}

void ShortcutMap::bind(Action a, std::vector<KeyChord> cs) {
    std::erase_if(entries_, [&](const Entry& e) {
        return e.action == a || std::find(cs.begin(), cs.end(), e.chord) != cs.end();
    });
    for (const auto& c : cs) entries_.push_back({c, a});
}

std::vector<std::string> ShortcutMap::apply_json(const std::string& text) {
    std::vector<std::string> problems;
    auto j = nlohmann::json::parse(text, nullptr, false, true);
    if (!j.is_object()) return {"shortcuts.json is not a JSON object"};
    for (auto& [key, val] : j.items()) {
        auto a = action_from_name(key);
        if (!a) {
            problems.push_back("unknown action: " + key);
            continue;
        }
        std::vector<KeyChord> cs;
        auto add = [&](const nlohmann::json& v) {
            if (!v.is_string()) return;
            if (auto c = parse_chord(v.get<std::string>())) cs.push_back(*c);
            else problems.push_back("bad key for " + key + ": " + v.get<std::string>());
        };
        if (val.is_array())
            for (auto& v : val) add(v);
        else add(val);
        bind(*a, std::move(cs));
    }
    return problems;
}

std::string ShortcutMap::to_json() const {
    nlohmann::json j = nlohmann::json::object();
    for (size_t i = 1; i < static_cast<size_t>(Action::kCount); ++i) {
        auto cs = chords(static_cast<Action>(i));
        auto arr = nlohmann::json::array();
        for (auto& c : cs) arr.push_back(format_chord(c));
        j[std::string(kNames[i])] = arr;
    }
    return j.dump(2);
}

} // namespace dvexo::core
