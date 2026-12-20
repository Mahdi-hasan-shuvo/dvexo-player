#include "platform/single_instance.h"

#include "common/clock.h"

#include <cstdint>
#include <cstring>
#include <sddl.h>
#include <utility>

namespace dvexo::platform {
namespace {

constexpr uint32_t kMagic = 0x50585644; // 'DVXP' little-endian
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderBytes = 3 * sizeof(uint32_t);
constexpr uint32_t kMaxArgs = 10000; // sanity bound for a hostile/garbled payload

std::wstring user_sid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    std::wstring out;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    if (size > 0) {
        std::vector<unsigned char> buf(size);
        if (GetTokenInformation(token, TokenUser, buf.data(), size, &size)) {
            LPWSTR str = nullptr;
            if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &str)) {
                out = str;
                LocalFree(str);
            }
        }
    }
    CloseHandle(token);
    return out;
}

bool is_passthrough(const std::wstring& a) {
    return a.empty() || a.front() == L'-' || a.find(L"://") != std::wstring::npos;
}

std::wstring absolute(const std::wstring& a) {
    DWORD n = GetFullPathNameW(a.c_str(), 0, nullptr, nullptr);
    if (n == 0) return a;
    std::wstring out(n, L'\0');
    n = GetFullPathNameW(a.c_str(), n, out.data(), nullptr);
    if (n == 0 || n >= out.size()) return a;
    out.resize(n);
    return out;
}

HWND find_primary(const wchar_t* cls) {
    if (HWND w = FindWindowW(cls, nullptr)) return w;
    return FindWindowExW(HWND_MESSAGE, nullptr, cls, nullptr);
}

} // namespace

std::wstring default_instance_name() {
    std::wstring sid = user_sid();
    if (sid.empty()) sid = L"nosid";
    return L"Local\\DvexoPlayer-" + sid;
}

SingleInstance::SingleInstance(std::wstring mutex_name) : name_(std::move(mutex_name)) {}

SingleInstance::~SingleInstance() {
    if (mutex_) CloseHandle(mutex_);
}

SingleInstance::SingleInstance(SingleInstance&& other) noexcept
    : name_(std::move(other.name_)), mutex_(std::exchange(other.mutex_, nullptr)),
      primary_(std::exchange(other.primary_, false)) {}

SingleInstance& SingleInstance::operator=(SingleInstance&& other) noexcept {
    if (this != &other) {
        if (mutex_) CloseHandle(mutex_);
        name_ = std::move(other.name_);
        mutex_ = std::exchange(other.mutex_, nullptr);
        primary_ = std::exchange(other.primary_, false);
    }
    return *this;
}

bool SingleInstance::try_become_primary() {
    if (mutex_) return primary_;
    mutex_ = CreateMutexW(nullptr, FALSE, name_.c_str());
    // A failure to create the mutex (should not happen) must not block startup: act as primary.
    primary_ = mutex_ == nullptr || GetLastError() != ERROR_ALREADY_EXISTS;
    return primary_;
}

bool try_become_primary() {
    static SingleInstance instance;
    return instance.try_become_primary();
}

void hold_setup_mutex() {
    static HANDLE h = CreateMutexW(nullptr, FALSE, kSetupMutexName);
    (void)h;
}

std::vector<unsigned char> encode_copydata(const std::vector<std::wstring>& args) {
    size_t chars = 0;
    for (const auto& a : args)
        chars += a.size() + 1;
    std::vector<unsigned char> out(kHeaderBytes + chars * sizeof(wchar_t));
    const uint32_t header[3] = {kMagic, kVersion, static_cast<uint32_t>(args.size())};
    std::memcpy(out.data(), header, kHeaderBytes);
    unsigned char* p = out.data() + kHeaderBytes;
    for (const auto& a : args) {
        const size_t bytes = (a.size() + 1) * sizeof(wchar_t);
        std::memcpy(p, a.c_str(), bytes);
        p += bytes;
    }
    return out;
}

std::optional<std::vector<std::wstring>> decode_copydata(const COPYDATASTRUCT* cds) {
    if (!cds || cds->dwData != kCopyDataOpenFiles || !cds->lpData || cds->cbData < kHeaderBytes)
        return std::nullopt;
    const auto* bytes = static_cast<const unsigned char*>(cds->lpData);
    uint32_t header[3];
    std::memcpy(header, bytes, kHeaderBytes);
    if (header[0] != kMagic || header[1] != kVersion || header[2] > kMaxArgs) return std::nullopt;
    const size_t body = cds->cbData - kHeaderBytes;
    if (body % sizeof(wchar_t) != 0) return std::nullopt;

    // Copy out to an aligned buffer; the sender's buffer has no alignment guarantee.
    std::wstring all(body / sizeof(wchar_t), L'\0');
    if (body) std::memcpy(all.data(), bytes + kHeaderBytes, body);

    std::vector<std::wstring> out;
    out.reserve(header[2]);
    size_t pos = 0;
    for (uint32_t i = 0; i < header[2]; ++i) {
        const size_t end = all.find(L'\0', pos);
        if (end == std::wstring::npos) return std::nullopt; // unterminated string
        out.emplace_back(all, pos, end - pos);
        pos = end + 1;
    }
    if (pos != all.size()) return std::nullopt; // trailing garbage
    return out;
}

bool forward_to_primary(const std::vector<std::wstring>& args, DWORD timeout_ms,
                        const wchar_t* window_class) {
    std::vector<std::wstring> fixed;
    fixed.reserve(args.size());
    for (const auto& a : args)
        fixed.push_back(is_passthrough(a) ? a : absolute(a));
    const std::vector<unsigned char> payload = encode_copydata(fixed);

    COPYDATASTRUCT cds{};
    cds.dwData = kCopyDataOpenFiles;
    cds.cbData = static_cast<DWORD>(payload.size());
    cds.lpData = const_cast<unsigned char*>(payload.data());

    const int64_t deadline = now_ms() + timeout_ms;
    for (;;) {
        if (HWND w = find_primary(window_class)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid) AllowSetForegroundWindow(pid);
            const int64_t left = deadline - now_ms();
            DWORD_PTR result = 0;
            const UINT wait = static_cast<UINT>(left > 0 ? left : 1);
            if (SendMessageTimeoutW(w, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                                    SMTO_ABORTIFHUNG | SMTO_BLOCK, wait, &result) &&
                result == TRUE)
                return true;
            return false; // window exists but refused or hung; caller opens its own window
        }
        if (now_ms() >= deadline) return false;
        Sleep(25); // primary holds the mutex but has not created its window yet
    }
}

void bring_to_front(HWND hwnd) {
    if (!hwnd) return;
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}

} // namespace dvexo::platform
