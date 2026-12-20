#pragma once
// WorkerClient: the player's side of the worker protocol (see ipc_protocol.h).
// Connects to a running worker.exe or starts one (from the player's folder),
// sends requests, and delivers events on a background thread.
//
// Crash isolation: if the worker dies, every request still waiting gets an
// "error" event with code "worker_disconnected"; the next send() starts a new
// worker. Nothing here can take the player down with it.
#include "common/result.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace dvexo::worker {

class PipeConnection;

struct WorkerEvent {
    int64_t id = 0;    // request id
    std::string event; // "progress" | "result" | "error"
    nlohmann::json data;
};

class WorkerClient {
public:
    struct Options {
        std::filesystem::path worker_exe;     // default: <exe_dir>/worker.exe
        std::wstring pipe_name;               // default: default_pipe_name()
        std::vector<std::wstring> extra_args; // passed to a spawned worker (tests: --idle-ms)
        int connect_timeout_ms = 5000;
        bool spawn = true; // start the worker when no one is listening
        // Called on the client's reader thread. Keep it short; marshal to the UI thread yourself.
        // Do not call send() or disconnect() synchronously from inside it (post the call instead).
        std::function<void(const WorkerEvent&)> on_event;
    };

    explicit WorkerClient(Options options);
    ~WorkerClient();
    WorkerClient(const WorkerClient&) = delete;
    WorkerClient& operator=(const WorkerClient&) = delete;

    // Sends a request; connects (and spawns) first if needed. Returns the request id.
    // May block up to connect_timeout_ms the first time; call off the UI thread when possible.
    Result<int64_t> send(std::string_view type, const nlohmann::json& params = nlohmann::json::object());

    [[nodiscard]] bool connected() const;
    void disconnect();

private:
    Status ensure_connected();
    void teardown(bool intentional);
    void reader_loop(std::shared_ptr<PipeConnection> conn);
    void fail_pending(const std::string& message);

    Options opts_;
    std::mutex connect_mu_;            // one connect/spawn at a time
    std::atomic<bool> closing_{false}; // disconnect() in progress: no "worker_disconnected" errors
    mutable std::mutex mu_;            // conn_, reader_, pending_
    std::shared_ptr<PipeConnection> conn_;
    std::thread reader_;
    std::set<int64_t> pending_;
    std::atomic<int64_t> next_id_{1};
};

} // namespace dvexo::worker
