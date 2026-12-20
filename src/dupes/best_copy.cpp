#include "dupes/best_copy.h"

namespace dvexo::dupes {

bool better_copy(const GroupItem& a, const GroupItem& b) {
    const int64_t pa = static_cast<int64_t>(a.info.width) * a.info.height;
    const int64_t pb = static_cast<int64_t>(b.info.width) * b.info.height;
    if (pa != pb) return pa > pb;
    if (a.info.bitrate != b.info.bitrate) return a.info.bitrate > b.info.bitrate;
    if (a.file.size != b.file.size) return a.file.size > b.file.size;
    return a.file.mtime < b.file.mtime;
}

size_t suggest_best(const std::vector<GroupItem>& items) {
    size_t best = 0;
    for (size_t i = 1; i < items.size(); ++i)
        if (better_copy(items[i], items[best])) best = i;
    return best;
}

} // namespace dvexo::dupes
