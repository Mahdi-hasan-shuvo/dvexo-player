#pragma once
// WorkerServer: named-pipe server of worker.exe. Accepts any number of local
// same-user clients, runs their requests on a JobSystem and exits after
// `idle_ms` with no clients and no jobs (or on a "shutdown" request).
#include "worker/job_system.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

namespace dvexo::worker {

class PipeConnection;

struct ServerOptions {
    std::wstring pipe_name;
    int idle_ms = 30000;
};

class WorkerServer {
public:
    explicit WorkerServer(ServerOptions options);
    ~WorkerServer();

    // Blocks until idle timeout or shutdown. Returns the process exit code.
    int run();
    void request_stop();

private:
    struct Session;
    HANDLE create_instance(bool first);
    void serve(std::shared_ptr<Session> s);
    void handle(const std::shared_ptr<Session>& s, const std::string& raw);
    void reap_sessions();
    [[nodiscard]] bool idle() const;

    ServerOptions opts_;
    HANDLE stop_event_;
    std::atomic<int64_t> last_activity_ms_;
    std::atomic<int> live_sessions_{0};
    std::atomic<uint64_t> next_serial_{1};
    std::mutex sessions_mu_;
    std::vector<std::shared_ptr<Session>> sessions_;
    void* security_descriptor_ = nullptr;
    // One lane per kind of work: a file action never waits behind a scan or a queue of thumbnails.
    // Last members: destroyed (joined) first, while everything their jobs use still exists.
    JobSystem scans_{1}, previews_{1}, actions_{1};
};

} // namespace dvexo::worker
