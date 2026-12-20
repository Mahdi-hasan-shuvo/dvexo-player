#pragma once
// Next/previous navigation through the images of one folder, in Explorer-like
// natural order ("img2" < "img10", case-insensitive, Bangla-safe). Wraps around.
// Files that disappear (deleted, moved) are dropped when navigation reaches them.
#include "common/result.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace dvexo::imageview {

class FolderNavigator {
public:
    using Filter = std::function<bool(const std::filesystem::path&)>;

    // Lists the folder of `file`. The opened file is always part of the list, even if
    // the filter rejects it. Default filter: is_supported_image().
    Status open(const std::filesystem::path& file, Filter filter = {});
    // Re-lists the folder, keeping the current file selected if it still exists.
    Status refresh();

    [[nodiscard]] bool empty() const { return files_.empty(); }
    [[nodiscard]] size_t count() const { return files_.size(); }
    [[nodiscard]] size_t index() const { return index_; }
    [[nodiscard]] std::span<const std::filesystem::path> files() const { return files_; }
    // Current file; empty path when the list is empty or the current file was removed.
    [[nodiscard]] std::filesystem::path current() const;

    std::optional<std::filesystem::path> next();
    std::optional<std::filesystem::path> previous();
    std::optional<std::filesystem::path> go_to(size_t index);

    // Tell the navigator a file is gone (e.g. after sending it to the Recycle Bin).
    void remove(const std::filesystem::path& file);

    // Testing hook: replaces the file-exists check.
    void set_exists_check(std::function<bool(const std::filesystem::path&)> fn) { exists_ = std::move(fn); }

    // Natural-order comparison used for sorting (file name only). Pure.
    static bool name_less(const std::filesystem::path& a, const std::filesystem::path& b);

private:
    std::optional<std::filesystem::path> step(int dir);
    bool file_exists(const std::filesystem::path& p) const;

    std::filesystem::path folder_;
    Filter filter_;
    std::vector<std::filesystem::path> files_;
    size_t index_ = 0;
    bool current_removed_ = false;
    std::function<bool(const std::filesystem::path&)> exists_;
};

} // namespace dvexo::imageview
