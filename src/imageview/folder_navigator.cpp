#include "imageview/folder_navigator.h"

#include "common/paths.h"
#include "common/strings.h"
#include "imageview/wic_decoder.h"

#include <algorithm>

#include <windows.h>

namespace dvexo::imageview {

namespace {

bool same_path(const std::filesystem::path& a, const std::filesystem::path& b) {
    return fold_case(a.wstring()) == fold_case(b.wstring());
}

Result<std::vector<std::filesystem::path>> list_dir(const std::filesystem::path& dir,
                                                    const FolderNavigator::Filter& filter) {
    std::vector<std::filesystem::path> out;
    WIN32_FIND_DATAW fd{};
    const std::wstring pattern = paths::long_path(dir / L"*");
    HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) return out;
        return Error{"cannot list folder (error " + std::to_string(e) + ")"};
    }
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::filesystem::path p = dir / fd.cFileName;
        if (filter(p)) out.push_back(std::move(p));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

} // namespace

bool FolderNavigator::name_less(const std::filesystem::path& a, const std::filesystem::path& b) {
    const std::wstring an = a.filename().wstring(), bn = b.filename().wstring();
    if (natural_less(an, bn)) return true;
    if (natural_less(bn, an)) return false;
    return an < bn; // deterministic tie-break
}

bool FolderNavigator::file_exists(const std::filesystem::path& p) const {
    if (exists_) return exists_(p);
    DWORD a = GetFileAttributesW(paths::long_path(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

Status FolderNavigator::open(const std::filesystem::path& file, Filter filter) {
    filter_ = filter ? std::move(filter)
                     : Filter([](const std::filesystem::path& p) { return is_supported_image(p); });
    folder_ = file.parent_path();
    files_.clear();
    index_ = 0;
    current_removed_ = false;
    auto listed = list_dir(folder_, filter_);
    if (!listed) {
        files_.push_back(file); // still show the opened file
        return Error{listed.error()};
    }
    files_ = std::move(listed.value());
    if (std::none_of(files_.begin(), files_.end(), [&](const auto& p) { return same_path(p, file); }))
        files_.push_back(file);
    std::sort(files_.begin(), files_.end(), name_less);
    auto it = std::find_if(files_.begin(), files_.end(), [&](const auto& p) { return same_path(p, file); });
    index_ = static_cast<size_t>(it - files_.begin());
    return ok_status();
}

Status FolderNavigator::refresh() {
    const std::filesystem::path cur = current();
    auto listed = list_dir(folder_, filter_);
    if (!listed) return Error{listed.error()};
    files_ = std::move(listed.value());
    // Keep the file the user is looking at even if the filter does not list it.
    if (!cur.empty() && file_exists(cur) &&
        std::none_of(files_.begin(), files_.end(), [&](const auto& p) { return same_path(p, cur); }))
        files_.push_back(cur);
    std::sort(files_.begin(), files_.end(), name_less);
    current_removed_ = false;
    if (files_.empty()) {
        index_ = 0;
        return ok_status();
    }
    auto it = std::find_if(files_.begin(), files_.end(), [&](const auto& p) { return same_path(p, cur); });
    if (it != files_.end()) {
        index_ = static_cast<size_t>(it - files_.begin());
    } else {
        // Current vanished: point at the file that now occupies its sorted position.
        auto lb = std::lower_bound(files_.begin(), files_.end(), cur, name_less);
        index_ = lb == files_.end() ? 0 : static_cast<size_t>(lb - files_.begin());
        current_removed_ = !cur.empty();
    }
    return ok_status();
}

std::filesystem::path FolderNavigator::current() const {
    if (files_.empty() || current_removed_) return {};
    return files_[index_];
}

void FolderNavigator::remove(const std::filesystem::path& file) {
    auto it = std::find_if(files_.begin(), files_.end(), [&](const auto& p) { return same_path(p, file); });
    if (it == files_.end()) return;
    const size_t i = static_cast<size_t>(it - files_.begin());
    files_.erase(it);
    if (files_.empty()) {
        index_ = 0;
        current_removed_ = false;
        return;
    }
    if (i < index_) {
        --index_;
    } else if (i == index_) {
        current_removed_ = true; // index_ now names the following file
        if (index_ >= files_.size()) index_ = 0;
    }
}

std::optional<std::filesystem::path> FolderNavigator::step(int dir) {
    while (!files_.empty()) {
        const size_t n = files_.size();
        size_t cand;
        if (current_removed_) {
            cand = dir > 0 ? index_ % n : (index_ + n - 1) % n;
        } else {
            if (n == 1 && file_exists(files_[index_])) return files_[index_];
            cand = dir > 0 ? (index_ + 1) % n : (index_ + n - 1) % n;
        }
        if (file_exists(files_[cand])) {
            index_ = cand;
            current_removed_ = false;
            return files_[index_];
        }
        // Drop the missing file and try again from the same logical position.
        const bool was_removed = current_removed_;
        const size_t keep_index = index_;
        files_.erase(files_.begin() + static_cast<std::ptrdiff_t>(cand));
        if (files_.empty()) break;
        if (was_removed) {
            // The file following the removed one now sits at `cand`.
            index_ = cand % files_.size();
            current_removed_ = true;
        } else {
            index_ = cand < keep_index ? keep_index - 1 : keep_index;
        }
    }
    index_ = 0;
    current_removed_ = false;
    return std::nullopt;
}

std::optional<std::filesystem::path> FolderNavigator::next() {
    return step(+1);
}
std::optional<std::filesystem::path> FolderNavigator::previous() {
    return step(-1);
}

std::optional<std::filesystem::path> FolderNavigator::go_to(size_t index) {
    if (index >= files_.size()) return std::nullopt;
    index_ = index;
    current_removed_ = false;
    return files_[index_];
}

} // namespace dvexo::imageview
