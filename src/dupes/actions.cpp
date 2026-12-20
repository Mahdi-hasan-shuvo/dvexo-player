#include "dupes/actions.h"

#include "common/paths.h"
#include "common/strings.h"

#include <chrono>
#include <cstdio>
#include <format>
#include <mutex>

// <windows.h> must precede the other Win32 headers; keep clang-format from reordering.
// clang-format off
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>
// clang-format on

namespace dvexo::dupes {
namespace {

std::mutex g_log_mu;

std::string timestamp_utc() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", st.wYear, st.wMonth, st.wDay, st.wHour,
                       st.wMinute, st.wSecond);
}

void append_log(const std::filesystem::path& log, const char* action, const ActionResult& r) {
    if (log.empty()) return;
    std::lock_guard lock(g_log_mu);
    std::error_code ec;
    std::filesystem::create_directories(log.parent_path(), ec);
    FILE* f = _wfsopen(paths::long_path(log).c_str(), L"ab", _SH_DENYWR);
    if (!f) return;
    std::string line = std::format("{}\t{}\t{}\t{}", timestamp_utc(), action, narrow(r.path.wstring()),
                                   r.ok ? "ok" : "failed: " + r.error);
    if (!r.destination.empty()) line += "\t-> " + narrow(r.destination.wstring());
    line += "\r\n";
    fwrite(line.data(), 1, line.size(), f);
    fclose(f);
}

std::string describe_error(DWORD code) {
    switch (code) {
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return "file is in use by another program";
    case ERROR_ACCESS_DENIED:
        return "access denied (read-only or protected)";
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return "file not found";
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        return "destination exists";
    default:
        return "win32 error " + std::to_string(code);
    }
}

std::string describe_hr(HRESULT hr) {
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32) return describe_error(HRESULT_CODE(hr));
    if (hr == COPYENGINE_E_SHARING_VIOLATION_SRC) return "file is in use by another program";
    if (hr == COPYENGINE_E_ACCESS_DENIED_SRC) return "access denied (read-only or protected)";
    if (hr == COPYENGINE_E_RECYCLE_BIN_NOT_FOUND) return "this drive has no Recycle Bin";
    if (hr == COPYENGINE_E_USER_CANCELLED || hr == E_ABORT) return "cancelled";
    return std::format("error 0x{:08X}", static_cast<uint32_t>(hr));
}

// Collects per-item results from IFileOperation.
class Sink final : public IFileOperationProgressSink {
public:
    HRESULT result = S_OK;
    bool would_nuke = false;
    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IFileOperationProgressSink) {
            *ppv = static_cast<IFileOperationProgressSink*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++ref_; }
    IFACEMETHODIMP_(ULONG) Release() override { return --ref_; } // stack object
    IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT hr, IShellItem*) override {
        result = hr;
        return S_OK;
    }
    IFACEMETHODIMP StartOperations() override { return S_OK; }
    IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override {
        return S_OK;
    }
    IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override {
        return S_OK;
    }
    // The shell sets TSF_DELETE_RECYCLE_IF_POSSIBLE only when the item will really go to the
    // Recycle Bin. Without it (network share, no bin on the drive, file too large for the bin) the
    // delete would be permanent, so abort instead.
    IFACEMETHODIMP PreDeleteItem(DWORD flags, IShellItem*) override {
        if (!(flags & TSF_DELETE_RECYCLE_IF_POSSIBLE)) {
            would_nuke = true;
            return E_ABORT;
        }
        return S_OK;
    }
    IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override {
        return S_OK;
    }
    IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    IFACEMETHODIMP ResetTimer() override { return S_OK; }
    IFACEMETHODIMP PauseTimer() override { return S_OK; }
    IFACEMETHODIMP ResumeTimer() override { return S_OK; }

private:
    ULONG ref_ = 1;
};

// Recycles one file. One operation per file gives exact per-file results and
// lets the rest continue when one fails.
ActionResult recycle_one(const std::filesystem::path& file) {
    ActionResult r;
    r.path = file;
    const std::wstring p = paths::long_path(file);
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        r.error = describe_error(GetLastError());
        return r;
    }
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        r.error = "is a folder (only files are handled)";
        return r;
    }
    if (attrs & FILE_ATTRIBUTE_READONLY) {
        r.error = "file is read-only";
        return r;
    }
    // Detect locks up front: the shell would otherwise show its own "file in use" dialog.
    {
        HANDLE h = CreateFileW(p.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            r.error = describe_error(GetLastError());
            return r;
        }
        CloseHandle(h);
    }
    // The shell does not accept \\?\ prefixes; use the plain absolute path.
    wil::com_ptr_nothrow<IShellItem> item;
    HRESULT hr = SHCreateItemFromParsingName(file.wstring().c_str(), nullptr, IID_PPV_ARGS(&item));
    if (FAILED(hr)) {
        r.error = describe_hr(hr);
        return r;
    }
    wil::com_ptr_nothrow<IFileOperation> op;
    hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op));
    if (FAILED(hr)) {
        r.error = describe_hr(hr);
        return r;
    }
    // FOF_ALLOWUNDO + FOFX_RECYCLEONDELETE: send to the Recycle Bin. No UI: the player shows its own
    // confirmation before this is ever called. Permanent deletes are blocked in Sink::PreDeleteItem.
    hr = op->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT |
                               FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE);
    if (FAILED(hr)) {
        r.error = describe_hr(hr);
        return r;
    }
    Sink sink;
    DWORD cookie = 0;
    op->Advise(&sink, &cookie);
    hr = op->DeleteItem(item.get(), nullptr);
    if (SUCCEEDED(hr)) hr = op->PerformOperations();
    BOOL aborted = FALSE;
    op->GetAnyOperationsAborted(&aborted);
    op->Unadvise(cookie);
    if (sink.would_nuke)
        r.error = "cannot go to the Recycle Bin (network drive or bin disabled); not deleted";
    else if (FAILED(hr))
        r.error = describe_hr(hr);
    else if (FAILED(sink.result))
        r.error = describe_hr(sink.result);
    else if (aborted)
        r.error = "cancelled";
    else if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES)
        r.error = "file still present";
    else
        r.ok = true;
    return r;
}

std::filesystem::path unique_destination(const std::filesystem::path& dir,
                                         const std::filesystem::path& name) {
    std::filesystem::path cand = dir / name;
    const std::wstring stem = name.stem().wstring();
    const std::wstring ext = name.extension().wstring();
    for (int n = 2; GetFileAttributesW(paths::long_path(cand).c_str()) != INVALID_FILE_ATTRIBUTES; ++n)
        cand = dir / (stem + L" (" + std::to_wstring(n) + L")" + ext);
    return cand;
}

} // namespace

std::filesystem::path default_action_log() {
    return paths::log_dir() / L"dupes_actions.log";
}

std::vector<ActionResult> recycle_files(const std::vector<std::filesystem::path>& files,
                                        const std::filesystem::path& action_log) {
    std::vector<ActionResult> out;
    // COM for the shell; S_FALSE / RPC_E_CHANGED_MODE are fine (already initialised).
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    for (const auto& f : files) {
        out.push_back(recycle_one(f));
        append_log(action_log, "recycle", out.back());
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return out;
}

std::vector<ActionResult> move_files(const std::vector<std::filesystem::path>& files,
                                     const std::filesystem::path& dest_dir,
                                     const std::filesystem::path& action_log) {
    std::vector<ActionResult> out;
    std::error_code ec;
    std::filesystem::create_directories(dest_dir, ec);
    for (const auto& f : files) {
        ActionResult r;
        r.path = f;
        const DWORD attrs = GetFileAttributesW(paths::long_path(f).c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            r.error = describe_error(GetLastError());
        } else if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            r.error = "is a folder (only files are handled)";
        } else {
            auto dest = unique_destination(dest_dir, f.filename());
            // No REPLACE_EXISTING: never overwrite. COPY_ALLOWED: cross-volume moves (copy + delete).
            if (MoveFileExW(paths::long_path(f).c_str(), paths::long_path(dest).c_str(),
                            MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) {
                r.ok = true;
                r.destination = dest;
            } else {
                r.error = describe_error(GetLastError());
            }
        }
        out.push_back(r);
        append_log(action_log, "move", out.back());
    }
    return out;
}

} // namespace dvexo::dupes
