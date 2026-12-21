#include "core/playlist.h"

#include "common/strings.h"

#include <algorithm>
#include <numeric>

namespace dvexo::core {

Playlist Playlist::from_folder(const Path& given, const Filter& accept) {
    Playlist pl;
    Path file = given;
    const bool url = given.native().find(L"://") != Path::string_type::npos;
    if (!url) file.make_preferred();  // "C:/a/b.mp4" must match the listed "C:\\a\\b.mp4"
    std::vector<Path> items;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(file.parent_path(), ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code fec;
        if (!it->is_regular_file(fec)) continue;
        if (accept && !accept(it->path())) continue;
        items.push_back(it->path());
    }
    std::sort(items.begin(), items.end(),
              [](const Path& a, const Path& b) { return natural_less(a.filename().wstring(), b.filename().wstring()); });
    auto key = fold_case(file.wstring());
    size_t cur = items.size();
    for (size_t i = 0; i < items.size(); ++i)
        if (fold_case(items[i].wstring()) == key) cur = i;
    if (cur == items.size()) {  // not matched by filter (or unreadable dir): keep it anyway
        items.insert(items.begin(), file);
        cur = 0;
    }
    pl.set_items(std::move(items), cur);
    return pl;
}

void Playlist::clear() {
    items_.clear();
    order_.clear();
    current_.reset();
}

void Playlist::set_items(std::vector<Path> items, size_t current) {
    items_ = std::move(items);
    current_ = items_.empty() ? std::nullopt : std::optional<size_t>(std::min(current, items_.size() - 1));
    rebuild_order(seed_);
}

void Playlist::append(const Path& p) {
    items_.push_back(p);
    order_.push_back(items_.size() - 1);
    if (!current_) current_ = 0;
}

void Playlist::insert_next(const Path& p) {
    if (!current_) {
        append(p);
        return;
    }
    size_t at = *current_ + 1;
    items_.insert(items_.begin() + static_cast<ptrdiff_t>(at), p);
    for (auto& o : order_)
        if (o >= at) ++o;
    // Place it right after the current item in play order too.
    size_t pos = order_pos_of(*current_);
    order_.insert(order_.begin() + static_cast<ptrdiff_t>(pos + 1), at);
}

void Playlist::remove(size_t index) {
    if (index >= items_.size()) return;
    items_.erase(items_.begin() + static_cast<ptrdiff_t>(index));
    std::erase(order_, index);
    for (auto& o : order_)
        if (o > index) --o;
    if (items_.empty()) {
        current_.reset();
    } else if (current_) {
        if (*current_ > index) --*current_;
        else if (*current_ == index) current_ = std::min(index, items_.size() - 1);
    }
}

void Playlist::move(size_t from, size_t to) {
    if (from >= items_.size() || to >= items_.size() || from == to) return;
    auto remap = [&](size_t i) -> size_t {
        if (i == from) return to;
        if (from < to && i > from && i <= to) return i - 1;
        if (to < from && i >= to && i < from) return i + 1;
        return i;
    };
    Path p = std::move(items_[from]);
    items_.erase(items_.begin() + static_cast<ptrdiff_t>(from));
    items_.insert(items_.begin() + static_cast<ptrdiff_t>(to), std::move(p));
    for (auto& o : order_) o = remap(o);
    if (current_) current_ = remap(*current_);
    if (!shuffle_) std::iota(order_.begin(), order_.end(), size_t{0});
}

const Playlist::Path* Playlist::current() const { return current_ ? &items_[*current_] : nullptr; }

bool Playlist::set_current(size_t index) {
    if (index >= items_.size()) return false;
    current_ = index;
    return true;
}

std::optional<size_t> Playlist::index_of(const Path& p) const {
    auto key = fold_case(p.wstring());
    for (size_t i = 0; i < items_.size(); ++i)
        if (fold_case(items_[i].wstring()) == key) return i;
    return std::nullopt;
}

size_t Playlist::order_pos_of(size_t index) const {
    auto it = std::find(order_.begin(), order_.end(), index);
    return it == order_.end() ? 0 : static_cast<size_t>(it - order_.begin());
}

std::optional<size_t> Playlist::peek_next() const {
    if (!current_ || items_.empty()) return std::nullopt;
    size_t pos = order_pos_of(*current_);
    if (pos + 1 < order_.size()) return order_[pos + 1];
    if (repeat_ == RepeatMode::All) return order_.front();
    return std::nullopt;
}

std::optional<size_t> Playlist::next(bool user_initiated) {
    if (!current_) return std::nullopt;
    if (repeat_ == RepeatMode::One && !user_initiated) return current_;
    auto n = peek_next();
    if (!n && user_initiated && repeat_ == RepeatMode::One && !order_.empty()) n = order_.front();
    if (n) current_ = n;
    return n;
}

std::optional<size_t> Playlist::previous() {
    if (!current_) return std::nullopt;
    size_t pos = order_pos_of(*current_);
    if (pos > 0) current_ = order_[pos - 1];
    else if (repeat_ == RepeatMode::All) current_ = order_.back();
    else return std::nullopt;
    return current_;
}

void Playlist::set_shuffle(bool on, uint32_t seed) {
    shuffle_ = on;
    seed_ = seed;
    rebuild_order(seed);
}

void Playlist::rebuild_order(uint32_t seed) {
    order_.resize(items_.size());
    std::iota(order_.begin(), order_.end(), size_t{0});
    if (!shuffle_ || items_.size() < 2) return;
    std::mt19937 rng(seed);
    std::shuffle(order_.begin(), order_.end(), rng);
    // Current item first so "next" walks the rest of the shuffled list.
    if (current_) {
        auto it = std::find(order_.begin(), order_.end(), *current_);
        std::rotate(order_.begin(), it, it + 1);
    }
}

} // namespace dvexo::core
