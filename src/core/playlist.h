#pragma once
// Playlist: ordered items, a current index, shuffle order and repeat mode.
// Pure logic (no I/O except from_folder), fully unit tested.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <random>
#include <vector>

namespace dvexo::core {

enum class RepeatMode { Off, One, All };

class Playlist {
public:
    using Path = std::filesystem::path;
    using Filter = std::function<bool(const Path&)>;

    // Builds a playlist from every matching file in `file`'s folder (natural order) and
    // makes `file` current. Non-recursive. Unreadable folders yield just `file`.
    static Playlist from_folder(const Path& file, const Filter& accept);

    void clear();
    void set_items(std::vector<Path> items, size_t current = 0);
    void append(const Path& p);
    void insert_next(const Path& p);  // queue: plays right after the current item
    void remove(size_t index);
    void move(size_t from, size_t to);  // drag-to-reorder

    [[nodiscard]] bool empty() const { return items_.empty(); }
    [[nodiscard]] size_t size() const { return items_.size(); }
    [[nodiscard]] const std::vector<Path>& items() const { return items_; }
    [[nodiscard]] std::optional<size_t> current_index() const { return current_; }
    [[nodiscard]] const Path* current() const;
    bool set_current(size_t index);
    std::optional<size_t> index_of(const Path& p) const;

    // Navigation honours shuffle and repeat. Returns nullopt at the end (RepeatMode::Off).
    // `user_initiated`: true for Next/Prev buttons (RepeatMode::One then moves on).
    std::optional<size_t> next(bool user_initiated);
    std::optional<size_t> previous();
    [[nodiscard]] std::optional<size_t> peek_next() const;

    void set_shuffle(bool on, uint32_t seed = std::random_device{}());
    [[nodiscard]] bool shuffle() const { return shuffle_; }
    void set_repeat(RepeatMode m) { repeat_ = m; }
    [[nodiscard]] RepeatMode repeat() const { return repeat_; }

private:
    void rebuild_order(uint32_t seed);
    [[nodiscard]] size_t order_pos_of(size_t index) const;

    std::vector<Path> items_;
    std::vector<size_t> order_;  // play order (identity unless shuffled)
    std::optional<size_t> current_;
    bool shuffle_ = false;
    RepeatMode repeat_ = RepeatMode::Off;
    uint32_t seed_ = 0;
};

} // namespace dvexo::core
