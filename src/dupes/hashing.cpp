#include "dupes/hashing.h"

#include "common/paths.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <xxhash.h>

#include <windows.h>

namespace dvexo::dupes {
namespace {

struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    ~Handle() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
};

Error io_error(const char* what, DWORD code) {
    std::string reason;
    switch (code) {
    case ERROR_SHARING_VIOLATION:
        reason = "file is locked by another program";
        break;
    case ERROR_ACCESS_DENIED:
        reason = "access denied";
        break;
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        reason = "file not found";
        break;
    default:
        reason = "win32 error " + std::to_string(code);
        break;
    }
    return Error{std::string(what) + ": " + reason};
}

Result<bool> open_read(const std::filesystem::path& file, DWORD flags, Handle& out) {
    std::wstring p = paths::long_path(file);
    out.h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | flags, nullptr);
    if (out.h == INVALID_HANDLE_VALUE) return io_error("open", GetLastError());
    return true;
}

// Reads exactly `n` bytes (or up to EOF). Returns bytes read, or error.
Result<size_t> read_some(HANDLE h, uint8_t* buf, size_t n) {
    size_t total = 0;
    while (total < n) {
        DWORD got = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(n - total, 1u << 30));
        if (!ReadFile(h, buf + total, want, &got, nullptr)) return io_error("read", GetLastError());
        if (got == 0) break;
        total += got;
    }
    return total;
}

} // namespace

Result<uint64_t> quick_hash(const std::filesystem::path& file) {
    Handle f;
    if (auto r = open_read(file, FILE_FLAG_RANDOM_ACCESS, f); !r) return Error{r.error()};
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(f.h, &sz)) return io_error("size", GetLastError());
    const uint64_t size = static_cast<uint64_t>(sz.QuadPart);

    std::vector<uint8_t> buf(2 * kQuickChunk);
    size_t len = 0;
    if (size <= 2 * kQuickChunk) {
        auto r = read_some(f.h, buf.data(), static_cast<size_t>(size));
        if (!r) return Error{r.error()};
        len = r.value();
    } else {
        auto a = read_some(f.h, buf.data(), kQuickChunk);
        if (!a) return Error{a.error()};
        LARGE_INTEGER off{};
        off.QuadPart = static_cast<LONGLONG>(size - kQuickChunk);
        if (!SetFilePointerEx(f.h, off, nullptr, FILE_BEGIN)) return io_error("seek", GetLastError());
        auto b = read_some(f.h, buf.data() + a.value(), kQuickChunk);
        if (!b) return Error{b.error()};
        len = a.value() + b.value();
    }
    return XXH3_64bits_withSeed(buf.data(), len, size);
}

Result<Hash128> full_hash(const std::filesystem::path& file, ScanControl* control,
                          std::atomic<uint64_t>* bytes_read) {
    Handle f;
    if (auto r = open_read(file, FILE_FLAG_SEQUENTIAL_SCAN, f); !r) return Error{r.error()};

    struct StateDeleter {
        void operator()(XXH3_state_t* s) const { XXH3_freeState(s); }
    };
    std::unique_ptr<XXH3_state_t, StateDeleter> state(XXH3_createState());
    if (!state || XXH3_128bits_reset(state.get()) != XXH_OK) return Error{"xxhash init failed"};

    constexpr size_t kBuf = 1 << 20; // 1 MB reads: near-peak throughput on SSD and HDD
    auto buf = std::make_unique<uint8_t[]>(kBuf);
    int chunks = 0;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(f.h, buf.get(), static_cast<DWORD>(kBuf), &got, nullptr))
            return io_error("read", GetLastError());
        if (got == 0) break;
        XXH3_128bits_update(state.get(), buf.get(), got);
        if (bytes_read) bytes_read->fetch_add(got, std::memory_order_relaxed);
        if (control && (++chunks % 8) == 0 && !control->checkpoint()) return Error{"cancelled"};
    }
    XXH128_hash_t h = XXH3_128bits_digest(state.get());
    return Hash128{h.low64, h.high64};
}

} // namespace dvexo::dupes
