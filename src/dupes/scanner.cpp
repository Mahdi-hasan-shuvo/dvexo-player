#include "dupes/scanner.h"

#include "common/paths.h"
#include "common/strings.h"
#include "dupes/media_kind.h"

#include <set>
#include <string>

#include <windows.h>

namespace dvexo::dupes {
namespace {

std::wstring normalize_dir_key(const std::filesystem::path& p) {
    std::wstring s = std::filesystem::path(p).make_preferred().wstring();
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/'))
        s.pop_back();
    return fold_case(s);
}

bool kind_enabled(const ScanOptions& o, MediaKind k) {
    switch (k) {
    case MediaKind::Video:
        return o.videos;
    case MediaKind::Image:
        return o.images;
    case MediaKind::Audio:
        return o.audio;
    default:
        return o.other;
    }
}

std::string win32_message(DWORD code) {
    switch (code) {
    case ERROR_ACCESS_DENIED:
        return "access denied";
    case ERROR_PATH_NOT_FOUND:
    case ERROR_FILE_NOT_FOUND:
        return "not found";
    case ERROR_NOT_READY:
        return "device not ready";
    default:
        return "win32 error " + std::to_string(code);
    }
}

// Deleted files and restore points are not the user's files. A copy in the Recycle Bin must above all
// never count as "the copy that is kept": it is gone as soon as the bin is emptied.
bool is_system_store(std::wstring_view name) {
    const auto is = [name](std::wstring_view s) {
        return CompareStringOrdinal(name.data(), static_cast<int>(name.size()), s.data(), static_cast<int>(s.size()), TRUE) == CSTR_EQUAL;
    };
    return is(L"$RECYCLE.BIN") || is(L"RECYCLER") || is(L"System Volume Information");
}

class Walker {
public:
    Walker(const ScanOptions& o, ScanControl* c, const ProgressFn& p) : opts_(o), control_(c), progress_(p) {
        for (const auto& e : o.exclude)
            excluded_.insert(normalize_dir_key(e));
    }

    void walk(const std::filesystem::path& dir, bool recurse) {
        if (out_.cancelled) return;
        if (control_ && !control_->checkpoint()) {
            out_.cancelled = true;
            return;
        }
        if (excluded_.contains(normalize_dir_key(dir))) return;
        if (is_system_store(dir.filename().wstring())) return;
        // Visit each directory once even if it is reachable via two roots.
        if (!visited_.insert(normalize_dir_key(dir)).second) return;

        std::wstring pattern = paths::long_path(dir / L"*");
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                    FIND_FIRST_EX_LARGE_FETCH);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            if (err != ERROR_FILE_NOT_FOUND) out_.skipped.push_back({dir, win32_message(err)});
            return;
        }
        std::vector<std::filesystem::path> subdirs;
        do {
            std::wstring_view name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            const bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool is_reparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            if (is_dir) {
                // Junctions/symlinked folders can create loops or escape the chosen root.
                if (recurse && !is_reparse && !is_system_store(name)) subdirs.push_back(dir / std::wstring(name));
                continue;
            }
            // File symlinks would make "duplicates" of the same bytes; skip them. Cloud placeholders
            // (OneDrive) are also reparse points: hashing them would trigger downloads.
            if (is_reparse) continue;
            const uint64_t size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            if (size < opts_.min_size || size == 0) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_OFFLINE) continue;
            MediaKind kind = kind_from_extension(extension_of(name));
            if (!kind_enabled(opts_, kind)) continue;
            FileEntry e;
            e.path = dir / std::wstring(name);
            e.size = size;
            e.mtime = static_cast<int64_t>((static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) |
                                           fd.ftLastWriteTime.dwLowDateTime);
            e.kind = kind;
            out_.files.push_back(std::move(e));
            if (progress_ && (out_.files.size() % 256) == 0) {
                Progress p;
                p.phase = Phase::Enumerate;
                p.files_done = out_.files.size();
                p.current_file = dir.wstring();
                progress_(p);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        for (const auto& s : subdirs) {
            walk(s, true);
            if (out_.cancelled) return;
        }
    }

    ScanListing take() { return std::move(out_); }

private:
    const ScanOptions& opts_;
    ScanControl* control_;
    const ProgressFn& progress_;
    std::set<std::wstring> excluded_;
    std::set<std::wstring> visited_;
    ScanListing out_;
};

} // namespace

ScanListing enumerate_files(const ScanOptions& options, ScanControl* control, const ProgressFn& progress) {
    Walker w(options, control, progress);
    for (const auto& root : options.roots) {
        std::error_code ec;
        auto abs = std::filesystem::absolute(root, ec);
        w.walk(ec ? root : abs, options.include_subfolders);
    }
    return w.take();
}

} // namespace dvexo::dupes
