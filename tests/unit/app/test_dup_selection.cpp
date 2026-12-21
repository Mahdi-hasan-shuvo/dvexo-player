#include "app/dup_selection.h"

#include <doctest/doctest.h>

using namespace dvexo::app;

namespace {
DupGroup group(const char* kind, int n, int best, int64_t key) {
    DupGroup g;
    g.best = best;
    for (int i = 0; i < n; ++i) {
        DupFile f;
        f.path = L"C:\\" + std::to_wstring(key + i);
        f.kind = kind;
        f.width = 100 * (i + 1);
        f.height = 100;
        f.thumb_key = key + i;
        g.items.push_back(f);
    }
    return g;
}
int selected(const DupGroup& g) { return static_cast<int>(std::ranges::count_if(g.items, &DupFile::selected)); }
}  // namespace

TEST_CASE("select all takes every duplicate of one tab and leaves the best copy") {
    std::vector<DupGroup> gs{group("video", 3, 1, 10), group("image", 2, 0, 20), group("video", 2, 0, 30)};
    CHECK_FALSE(all_selected(gs, true));
    set_all_selected(gs, true, true);
    CHECK(selected(gs[0]) == 2);
    CHECK_FALSE(gs[0].items[1].selected);
    CHECK(selected(gs[1]) == 0);  // other tab untouched
    CHECK(selected(gs[2]) == 1);
    CHECK(all_selected(gs, true));
    CHECK_FALSE(all_selected(gs, false));
    set_all_selected(gs, true, false);
    CHECK(selected(gs[0]) == 0);
    CHECK_FALSE(all_selected({}, true));
}

TEST_CASE("a group always keeps one copy, also when the best one is selected by hand") {
    auto g = group("video", 3, 0, 1);
    CHECK(toggle_selected(g, 0));  // the best copy may be selected
    CHECK(toggle_selected(g, 1));
    CHECK_FALSE(toggle_selected(g, 2));  // the last one may not
    CHECK(selected(g) == 2);
    CHECK(toggle_selected(g, 0));  // deselect again
    CHECK(toggle_selected(g, 2));
    SUBCASE("removed copies do not count as kept") {
        auto h = group("video", 3, 0, 1);
        h.items[0].removed = true;
        CHECK(toggle_selected(h, 1));
        CHECK_FALSE(toggle_selected(h, 2));
        std::vector<DupGroup> gs{h};
        set_all_selected(gs, true, true);
        CHECK(selected(gs[0]) == 1);
    }
    SUBCASE("select all after selecting the best by hand keeps the best") {
        std::vector<DupGroup> gs{group("video", 3, 0, 1)};
        toggle_selected(gs[0], 0);
        set_all_selected(gs, true, true);
        CHECK_FALSE(gs[0].items[0].selected);
        CHECK(selected(gs[0]) == 2);
    }
}

TEST_CASE("drop_removed refreshes groups and the recommended copy") {
    std::vector<DupGroup> gs{group("video", 2, 0, 10), group("image", 4, 3, 20), group("video", 3, 0, 30),
                             group("image", 2, 0, 40)};
    gs[0].items[1].removed = true;  // one left: the group disappears
    gs[1].items[0].removed = true;  // the best copy stays best at its new index
    gs[2].items[0].removed = true;  // best gone: the highest resolution takes over
    drop_removed(gs);
    REQUIRE(gs.size() == 3);
    CHECK(gs[0].items.size() == 3);
    CHECK(gs[0].items[static_cast<size_t>(gs[0].best)].thumb_key == 23);
    CHECK(gs[1].items[static_cast<size_t>(gs[1].best)].thumb_key == 32);
    CHECK(gs[2].items.size() == 2);
    SUBCASE("a group with nothing left disappears") {
        for (auto& f : gs[0].items) f.removed = true;
        drop_removed(gs);
        CHECK(gs.size() == 2);
    }
}
