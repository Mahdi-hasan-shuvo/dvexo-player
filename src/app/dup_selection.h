#pragma once
// Duplicate results held by the player, and the rules for selecting files to remove. No UI, no I/O.
// The one rule that must never break: every group keeps at least one copy.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

namespace dvexo::app {

struct DupFile {
    std::filesystem::path path;
    std::string kind;  // video | image
    uint64_t size = 0;
    double duration = 0;
    int width = 0, height = 0;
    int64_t bitrate = 0;
    int64_t thumb_key = 0;  // identical copies share one picture
    bool selected = false;
    bool queued = false;  // waiting to be moved to the Recycle Bin
    bool removed = false, failed = false;
    std::wstring status;
};

struct DupGroup {
    std::string match;  // exact | similar_video | similar_image
    double distance = 0;
    int best = 0;
    std::vector<DupFile> items;
    [[nodiscard]] bool is_video() const;
};

// Copies that would stay if the current selection were removed.
inline int64_t unselected_left(const DupGroup& g) {
    return std::ranges::count_if(g.items, [](const DupFile& f) { return !f.removed && !f.selected; });
}

// Selects or deselects one copy. Returns false (and changes nothing) when that would select the last
// copy the group has left.
inline bool toggle_selected(DupGroup& g, int index) {
    auto& f = g.items[static_cast<size_t>(index)];
    if (f.removed) return true;
    if (!f.selected && unselected_left(g) <= 1) return false;
    f.selected = !f.selected;
    return true;
}

// The copy "Select all" leaves alone: the recommended one, or the first one left if that is gone.
inline int kept_index(const DupGroup& g) {
    if (g.best >= 0 && g.best < static_cast<int>(g.items.size()) && !g.items[static_cast<size_t>(g.best)].removed)
        return g.best;
    for (size_t i = 0; i < g.items.size(); ++i)
        if (!g.items[i].removed) return static_cast<int>(i);
    return -1;
}

// All duplicates of one tab (videos or pictures).
inline void set_all_selected(std::vector<DupGroup>& groups, bool video, bool on) {
    for (auto& g : groups) {
        if (g.is_video() != video) continue;
        const int keep = kept_index(g);
        for (size_t i = 0; i < g.items.size(); ++i)
            g.items[i].selected = on && !g.items[i].removed && static_cast<int>(i) != keep;
    }
}

// True when no more copies can be selected in this tab.
inline bool all_selected(const std::vector<DupGroup>& groups, bool video) {
    bool any = false;
    for (const auto& g : groups) {
        if (g.is_video() != video) continue;
        any = true;
        if (unselected_left(g) > 1) return false;
    }
    return any;
}

// After a clean-up: drops removed files, then groups with fewer than two copies left, and picks a new
// recommended copy where the old one is gone.
inline void drop_removed(std::vector<DupGroup>& groups) {
    for (auto& g : groups) {
        if (std::ranges::none_of(g.items, &DupFile::removed)) continue;
        const int keep = kept_index(g);
        const auto best = keep == g.best ? g.items[static_cast<size_t>(keep)].path : std::filesystem::path();
        std::erase_if(g.items, [](const DupFile& f) { return f.removed; });
        auto it = std::ranges::find(g.items, best, &DupFile::path);
        if (it == g.items.end())
            it = std::ranges::max_element(g.items, {}, [](const DupFile& f) {
                return std::tuple(static_cast<int64_t>(f.width) * f.height, f.bitrate, f.size);
            });
        g.best = static_cast<int>(it - g.items.begin());
    }
    std::erase_if(groups, [](const DupGroup& g) { return g.items.size() < 2; });
}

inline bool DupGroup::is_video() const {
    if (match == "similar_video") return true;
    if (match == "similar_image") return false;
    return !items.empty() && items.front().kind == "video";
}

}  // namespace dvexo::app
