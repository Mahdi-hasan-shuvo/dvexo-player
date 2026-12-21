#include "worker/worker_client.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/paths.h"
#include "common/strings.h"
#include "worker/ipc_protocol.h"
#include "worker/pipe_io.h"

#include <windows.h>

namespace dvexo::worker {
namespace {

std::wstring quote(const std::wstring& s) {
    return L"\"" + s + L"\"";
}

// The pipe's server must be the worker.exe we expect, not a squatter.
bool server_is(HANDLE pipe, const std::filesystem::path& expected) {
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(pipe, &pid)) return false;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;
    std::wstring buf(32768, L'\0');
    DWORD n = static_cast<DWORD>(buf.size());
    const bool ok = QueryFullProcessImageNameW(proc, 0, buf.data(), &n) != 0;
    CloseHandle(proc);
    if (!ok) return false;
    buf.resize(n);
    std::error_code ec;
    auto canon_a = std::filesystem::weakly_canonical(buf, ec);
    auto canon_b = std::filesystem::weakly_canonical(expected, ec);
    return fold_case(canon_a.wstring()) == fold_case(canon_b.wstring());
}

} // namespace

WorkerClient::WorkerClient(Options options) : opts_(std::move(options)) {
    if (opts_.worker_exe.empty()) opts_.worker_exe = paths::exe_dir() / L"worker.exe";
    if (opts_.pipe_name.empty()) opts_.pipe_name = default_pipe_name();
}

WorkerClient::~WorkerClient() {
    disconnect();
}

bool WorkerClient::connected() const {
    std::lock_guard lock(mu_);
    return conn_ && !conn_->closed();
}

void WorkerClient::disconnect() {
    teardown(true);
}

void WorkerClient::teardown(bool intentional) {
    if (intentional) closing_ = true;
    std::shared_ptr<PipeConnection> conn;
    std::thread reader;
    {
        std::lock_guard lock(mu_);
        conn = std::move(conn_);
        reader = std::move(reader_);
    }
    if (conn) conn->close();
    if (reader.joinable()) {
        // Called from on_event (the reader thread itself): it is already on its way out.
        if (reader.get_id() == std::this_thread::get_id())
            reader.detach();
        else
            reader.join();
    }
    if (intentional) {
        std::lock_guard lock(mu_);
        pending_.clear(); // abandoned on purpose
    }
}

Status WorkerClient::ensure_connected() {
    std::lock_guard connect_lock(connect_mu_);
    {
        std::lock_guard lock(mu_);
        if (conn_ && !conn_->closed()) return ok_status();
    }
    teardown(false); // join a finished reader thread (it reports its own pending errors)

    const int64_t deadline = now_ms() + opts_.connect_timeout_ms;
    bool spawned = false;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    while (pipe == INVALID_HANDLE_VALUE) {
        pipe = CreateFileW(opts_.pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) break;
        const DWORD e = GetLastError();
        if (now_ms() > deadline) return Error{"worker did not answer (error " + std::to_string(e) + ")"};
        if (e == ERROR_PIPE_BUSY) {
            WaitNamedPipeW(opts_.pipe_name.c_str(), 200);
            continue;
        }
        if (e == ERROR_FILE_NOT_FOUND && opts_.spawn && !spawned) {
            std::wstring cmd = quote(opts_.worker_exe.wstring()) + L" --pipe " + quote(opts_.pipe_name);
            for (const auto& a : opts_.extra_args)
                cmd += L" " + a;
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            // Below-normal priority: scans must never compete with playback.
            if (!CreateProcessW(opts_.worker_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                                CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                                opts_.worker_exe.parent_path().c_str(), &si, &pi))
                return Error{"cannot start worker.exe (error " + std::to_string(GetLastError()) + ")"};
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            spawned = true;
        }
        Sleep(20);
    }
    DWORD mode = PIPE_READMODE_BYTE;
    SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr);
    if (!server_is(pipe, opts_.worker_exe)) {
        CloseHandle(pipe);
        return Error{"pipe server is not the expected worker.exe"};
    }
    auto conn = std::make_shared<PipeConnection>(pipe);
    closing_ = false;
    std::lock_guard lock(mu_);
    conn_ = conn;
    reader_ = std::thread([this, conn] { reader_loop(conn); });
    return ok_status();
}

Result<int64_t> WorkerClient::send(std::string_view type, const nlohmann::json& params) {
    const int64_t id = next_id_.fetch_add(1);
    nlohmann::json msg = {{"v", kProtocolVersion}, {"id", id}, {"type", type}, {"params", params}};
    const std::string text = msg.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    for (int attempt = 0; attempt < 2; ++attempt) {  // an idle worker may exit just as we write
        if (auto s = ensure_connected(); !s) return Error{s.error()};
        std::shared_ptr<PipeConnection> conn;
        {
            std::lock_guard lock(mu_);
            conn = conn_;
            pending_.insert(id);
        }
        if (conn && conn->write(text)) return id;
        if (conn) conn->close();
        std::lock_guard lock(mu_);
        if (pending_.erase(id) == 0) return id;  // already reported as failed: sending it again could run it twice
    }
    return Error{"worker connection lost"};
}

void WorkerClient::reader_loop(std::shared_ptr<PipeConnection> conn) {
    while (auto msg = conn->read()) {
        WorkerEvent ev;
        try {
            auto j = nlohmann::json::parse(*msg);
            ev.id = j.value("id", int64_t{0});
            ev.event = j.value("event", std::string{});
            ev.data = j.contains("data") ? j["data"] : nlohmann::json::object();
        } catch (const std::exception& e) {
            log::warn("worker client: bad message: {}", e.what());
            continue;
        }
        if (ev.event == evt::kResult || ev.event == evt::kError) {
            std::lock_guard lock(mu_);
            pending_.erase(ev.id);
        }
        if (opts_.on_event) opts_.on_event(ev);
    }
    conn->close();
    if (!closing_) fail_pending("the background worker stopped unexpectedly");
}

void WorkerClient::fail_pending(const std::string& message) {
    std::set<int64_t> ids;
    {
        std::lock_guard lock(mu_);
        ids.swap(pending_);
    }
    for (int64_t id : ids) {
        if (!opts_.on_event) break;
        WorkerEvent ev;
        ev.id = id;
        ev.event = std::string(evt::kError);
        ev.data = {{"code", err::kDisconnected}, {"message", message}};
        opts_.on_event(ev);
    }
}

} // namespace dvexo::worker
