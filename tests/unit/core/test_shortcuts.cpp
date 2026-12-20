#include "core/shortcuts.h"

#include <doctest/doctest.h>

#include <windows.h>

using namespace dvexo::core;

TEST_CASE("chord parse/format") {
    auto c = parse_chord("Ctrl+Shift+S");
    REQUIRE(c);
    CHECK(c->ctrl);
    CHECK(c->shift);
    CHECK(c->vk == 'S');
    CHECK(format_chord(*c) == "Ctrl+Shift+S");
    CHECK(parse_chord("[")->vk == VK_OEM_4);
    CHECK(parse_chord("F11")->vk == VK_F11);
    CHECK(parse_chord("right")->vk == VK_RIGHT);
    CHECK_FALSE(parse_chord("Hyper+X"));
    CHECK_FALSE(parse_chord(""));
}

TEST_CASE("defaults match spec keys") {
    auto m = ShortcutMap::defaults();
    CHECK(m.lookup({VK_OEM_4}) == Action::SpeedDown);
    CHECK(m.lookup({VK_OEM_6}) == Action::SpeedUp);
    CHECK(m.lookup({VK_OEM_5}) == Action::SpeedReset);
    CHECK(m.lookup({VK_OEM_COMMA}) == Action::FramePrev);
    CHECK(m.lookup({VK_OEM_PERIOD}) == Action::FrameNext);
    CHECK(m.lookup({VK_SPACE}) == Action::PlayPause);
}

TEST_CASE("defaults have no duplicate chords") {
    auto m = ShortcutMap::defaults();
    for (size_t i = 1; i < static_cast<size_t>(Action::kCount); ++i)
        for (auto& c : m.chords(static_cast<Action>(i))) CHECK(m.lookup(c) == static_cast<Action>(i));
}

TEST_CASE("user json overrides and steals chords") {
    auto m = ShortcutMap::defaults();
    auto problems = m.apply_json(R"({"mute": ["Space"], "bogus": "X", "seek_forward": ["Hyper+1"]})");
    CHECK(problems.size() == 2);
    CHECK(m.lookup({VK_SPACE}) == Action::Mute);
    CHECK(m.chords(Action::PlayPause).size() == 2);  // lost Space, kept media key + K
    auto again = ShortcutMap::defaults();
    again.apply_json(m.to_json());
    CHECK(again.lookup({VK_SPACE}) == Action::Mute);
}
