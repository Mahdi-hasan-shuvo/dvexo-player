#pragma once
// "Best copy" suggestion inside a duplicate group: highest resolution, then
// highest bitrate, then largest file, then oldest modification time.
#include "dupes/types.h"

#include <vector>

namespace dvexo::dupes {

// True when `a` is a better copy to keep than `b`.
bool better_copy(const GroupItem& a, const GroupItem& b);

// Index of the suggested copy; 0 for empty input.
size_t suggest_best(const std::vector<GroupItem>& items);

} // namespace dvexo::dupes
