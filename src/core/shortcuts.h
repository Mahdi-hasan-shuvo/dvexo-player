#pragma once
// Keyboard shortcut map: Action <-> key chords. Defaults are built in; a user
// shortcuts.json ({"seek_forward": ["Right"], ...}) overrides per action.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dvexo::core {

enum class Action : uint16_t {
    None,
    PlayPause, Stop, SeekForward, SeekBack, SeekForwardLarge, SeekBackLarge,
    FrameNext, FramePrev, SpeedUp, SpeedDown, SpeedReset,
    VolumeUp, VolumeDown, Mute, Fullscreen, ExitFullscreen, AlwaysOnTop, MiniPlayer,
    Next, Previous, OpenFile, OpenFolder, CycleAudio, CycleSubtitle, SubDelayPlus, SubDelayMinus,
    AbLoop, ChapterNext, ChapterPrev, Screenshot, ScreenshotNoSubs, MediaInfo, CaptureText,
    CopySubtitle, MarkIn, MarkOut, ExportClip, AddBookmark, Playlist, Duplicates, Settings,
    ToggleShuffle, CycleRepeat, Quit,
    kCount
};

struct KeyChord {
    uint16_t vk = 0;  // Win32 virtual-key code
    bool ctrl = false, shift = false, alt = false;
    bool operator==(const KeyChord&) const = default;
};

std::string_view action_name(Action a);  // stable JSON id, e.g. "seek_forward"
std::optional<Action> action_from_name(std::string_view name);

std::optional<KeyChord> parse_chord(std::string_view text);  // "Ctrl+Shift+S", "[", "Right", "Space"
std::string format_chord(const KeyChord& c);                  // inverse of parse_chord

class ShortcutMap {
public:
    static ShortcutMap defaults();
    // Applies a user JSON over the current map. Returns human-readable problems (ignored entries).
    std::vector<std::string> apply_json(const std::string& text);
    std::string to_json() const;

    Action lookup(const KeyChord& c) const;
    std::vector<KeyChord> chords(Action a) const;
    void bind(Action a, std::vector<KeyChord> chords);  // replaces; removes the chords from other actions

private:
    struct Entry {
        KeyChord chord;
        Action action;
    };
    std::vector<Entry> entries_;
};

} // namespace dvexo::core
