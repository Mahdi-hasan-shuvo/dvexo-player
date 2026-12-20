#include "worker/ipc_protocol.h"

#include <memory>

// clang-format off
#include <windows.h>
#include <sddl.h>
// clang-format on

namespace dvexo::worker {

std::wstring current_user_sid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    auto buf = std::make_unique<uint8_t[]>(size);
    std::wstring out;
    if (GetTokenInformation(token, TokenUser, buf.get(), size, &size)) {
        LPWSTR str = nullptr;
        if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.get())->User.Sid, &str)) {
            out = str;
            LocalFree(str);
        }
    }
    CloseHandle(token);
    return out;
}

std::wstring default_pipe_name() {
    std::wstring sid = current_user_sid();
    if (sid.empty()) {
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        sid = L"session" + std::to_wstring(session);
    }
    return L"\\\\.\\pipe\\dvexo-worker-" + sid;
}

} // namespace dvexo::worker
