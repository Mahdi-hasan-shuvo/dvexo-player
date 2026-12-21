#include "worker/server.h"

#include "common/clock.h"
#include "common/log.h"
#include "common/strings.h"
#include "worker/handlers.h"
#include "worker/ipc_protocol.h"
#include "worker/pipe_io.h"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <sddl.h>

namespace dvexo::worker {

using nlohmann::json;

struct WorkerServer::Session {
    uint64_t serial = 0;
    std::shared_ptr<PipeConnection> conn;
    std::thread thread;
    std::atomic<bool> done{false};
};

WorkerServer::WorkerServer(ServerOptions options)
    : opts_(std::move(options)),
      stop_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)), last_activity_ms_(now_ms()) {
    // Only the current user (and SYSTEM) may open the pipe. Protected DACL: no inheritance.
    const std::wstring sddl = L"D:P(A;;GA;;;" + current_user_sid() + L")(A;;GA;;;SY)";
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr))
        security_descriptor_ = sd;
    else
        log::error("worker: cannot build pipe DACL ({})", GetLastError());
}

WorkerServer::~WorkerServer() {
    request_stop();
    {
        std::lock_guard lock(sessions_mu_);
        for (auto& s : sessions_)
            s->conn->close();
    }
    scans_.cancel_all();
    for (auto& s : sessions_)
        if (s->thread.joinable()) s->thread.join();
    CloseHandle(stop_event_);
    if (security_descriptor_) LocalFree(security_descriptor_);
}

// Also with a client connected: it reconnects (and restarts the worker) when it needs one again,
// so an open player does not keep a decoder process in memory.
bool WorkerServer::idle() const {
    if (scans_.active() + previews_.active() + actions_.active() > 0) return false;
    return now_ms() - last_activity_ms_.load() > (live_sessions_.load() > 0 ? 2 : 1) * int64_t{opts_.idle_ms};
}

void WorkerServer::request_stop() {
    SetEvent(stop_event_);
}

HANDLE WorkerServer::create_instance(bool first) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), security_descriptor_, FALSE};
    return CreateNamedPipeW(
        opts_.pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES, 64 * 1024, 64 * 1024, 0, security_descriptor_ ? &sa : nullptr);
}

void WorkerServer::reap_sessions() {
    std::lock_guard lock(sessions_mu_);
    std::erase_if(sessions_, [](std::shared_ptr<Session>& s) {
        if (!s->done.load()) return false;
        if (s->thread.joinable()) s->thread.join();
        return true;
    });
}

int WorkerServer::run() {
    if (!security_descriptor_) return 3; // never serve with a default (wider) DACL
    bool first = true;
    HANDLE connect_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    int exit_code = 0;
    for (;;) {
        HANDLE pipe = create_instance(first);
        if (pipe == INVALID_HANDLE_VALUE) {
            log::error("worker: CreateNamedPipe failed ({})", GetLastError());
            exit_code = first ? 2 : 1; // 2: someone else owns the name
            break;
        }
        first = false;
        OVERLAPPED ov{};
        ov.hEvent = connect_event;
        ResetEvent(connect_event);
        bool connected = false;
        bool stop = false;
        if (ConnectNamedPipe(pipe, &ov)) {
            connected = true;
        } else {
            const DWORD e = GetLastError();
            if (e == ERROR_PIPE_CONNECTED)
                connected = true;
            else if (e != ERROR_IO_PENDING) {
                CloseHandle(pipe);
                continue;
            }
        }
        while (!connected && !stop) {
            HANDLE waits[2] = {connect_event, stop_event_};
            const DWORD w = WaitForMultipleObjects(2, waits, FALSE, 250);
            if (w == WAIT_OBJECT_0) {
                DWORD dummy = 0;
                connected = GetOverlappedResult(pipe, &ov, &dummy, FALSE) != 0;
                if (!connected) break;
            } else if (w == WAIT_OBJECT_0 + 1) {
                stop = true;
            } else {
                reap_sessions();
                if (idle()) {
                    log::info("worker: idle, exiting");
                    stop = true;
                }
            }
        }
        if (!connected) {
            CancelIoEx(pipe, &ov);
            DWORD dummy = 0;
            GetOverlappedResult(pipe, &ov, &dummy, TRUE);
            CloseHandle(pipe);
            if (stop) break;
            continue;
        }
        auto s = std::make_shared<Session>();
        s->serial = next_serial_.fetch_add(1);
        s->conn = std::make_shared<PipeConnection>(pipe);
        live_sessions_.fetch_add(1);
        last_activity_ms_ = now_ms();
        s->thread = std::thread([this, s] { serve(s); });
        std::lock_guard lock(sessions_mu_);
        sessions_.push_back(s);
    }
    CloseHandle(connect_event);
    return exit_code;
}

void WorkerServer::serve(std::shared_ptr<Session> s) {
    while (auto msg = s->conn->read()) {
        last_activity_ms_ = now_ms();
        handle(s, *msg);
    }
    // Nobody is left to receive results for this client's jobs.
    for (auto* lane : {&scans_, &previews_}) lane->cancel_prefix(std::to_string(s->serial) + ":");
    live_sessions_.fetch_sub(1);
    last_activity_ms_ = now_ms();
    s->done = true;
}

void WorkerServer::handle(const std::shared_ptr<Session>& s, const std::string& raw) {
    auto conn = s->conn;
    int64_t id = 0;
    json req;
    try {
        req = json::parse(raw);
        id = req.value("id", int64_t{0});
    } catch (const std::exception&) {
        send_event(*conn, 0, evt::kError, error_data(err::kBadRequest, "malformed JSON"));
        return;
    }
    if (req.value("v", 0) != kProtocolVersion) {
        send_event(*conn, id, evt::kError,
                   error_data(err::kVersion, "worker speaks protocol v" + std::to_string(kProtocolVersion)));
        return;
    }
    const std::string type = req.value("type", std::string{});
    const json params = req.contains("params") && req["params"].is_object() ? req["params"] : json::object();
    const std::string key_prefix = std::to_string(s->serial) + ":";

    if (type == req::kPing) {
        send_event(*conn, id, evt::kResult,
                   {{"pid", GetCurrentProcessId()}, {"version", kProtocolVersion}, {"jobs", scans_.active() + previews_.active() + actions_.active()}});
    } else if (type == req::kShutdown) {
        send_event(*conn, id, evt::kResult, json::object());
        scans_.cancel_all();
        request_stop();
    } else if (type == req::kDupesCancel || type == req::kDupesPause || type == req::kDupesResume) {
        const std::string key = key_prefix + std::to_string(params.value("job", int64_t{0}));
        bool found = type == req::kDupesCancel  ? scans_.cancel(key)
                     : type == req::kDupesPause ? scans_.pause(key)
                                                : scans_.resume(key);
        send_event(*conn, id, evt::kResult, {{"found", found}});
    } else if (type == req::kDupesScan || type == req::kDupesAction || type == req::kSeekPreview) {
        auto& lane = type == req::kDupesScan ? scans_ : type == req::kDupesAction ? actions_ : previews_;
        lane.submit(key_prefix + std::to_string(id), [this, conn, id, type, params](dupes::ScanControl& control) {
            run_job(*conn, id, type, params, control);
            last_activity_ms_ = now_ms();
        });
    } else {
        send_event(*conn, id, evt::kError, error_data(err::kUnknownType, "unknown request type: " + type));
    }
}

} // namespace dvexo::worker
