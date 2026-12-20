#include "worker/pipe_io.h"

#include "worker/ipc_protocol.h"

#include <cstring>

namespace dvexo::worker {

PipeConnection::PipeConnection(HANDLE pipe) : pipe_(pipe) {
    stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    read_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    write_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

PipeConnection::~PipeConnection() {
    close();
    if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
    CloseHandle(stop_);
    CloseHandle(read_event_);
    CloseHandle(write_event_);
}

void PipeConnection::close() {
    SetEvent(stop_);
    if (pipe_ != INVALID_HANDLE_VALUE) CancelIoEx(pipe_, nullptr);
}

bool PipeConnection::closed() const {
    return WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0;
}

bool PipeConnection::io(bool is_write, void* buf, DWORD n, HANDLE event) {
    auto* p = static_cast<uint8_t*>(buf);
    while (n > 0) {
        if (closed()) return false;
        OVERLAPPED ov{};
        ov.hEvent = event;
        ResetEvent(event);
        DWORD done = 0;
        BOOL ok = is_write ? WriteFile(pipe_, p, n, &done, &ov) : ReadFile(pipe_, p, n, &done, &ov);
        if (!ok) {
            if (GetLastError() != ERROR_IO_PENDING) return false;
            HANDLE waits[2] = {event, stop_};
            DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (w != WAIT_OBJECT_0) {
                CancelIoEx(pipe_, &ov);
                GetOverlappedResult(pipe_, &ov, &done, TRUE); // wait for the cancel to land
                return false;
            }
            if (!GetOverlappedResult(pipe_, &ov, &done, FALSE)) return false;
        }
        if (done == 0 && !is_write) return false; // EOF
        p += done;
        n -= done;
    }
    return true;
}

bool PipeConnection::write(std::string_view payload) {
    if (payload.size() > kMaxMessageBytes) return false;
    std::lock_guard lock(write_mu_);
    // Header and body in one buffer: one WriteFile, no interleaving issues.
    std::string frame(4 + payload.size(), '\0');
    const auto len = static_cast<uint32_t>(payload.size());
    std::memcpy(frame.data(), &len, 4);
    std::memcpy(frame.data() + 4, payload.data(), payload.size());
    return io(true, frame.data(), static_cast<DWORD>(frame.size()), write_event_);
}

std::optional<std::string> PipeConnection::read() {
    uint32_t len = 0;
    if (!io(false, &len, 4, read_event_)) return std::nullopt;
    if (len > kMaxMessageBytes) {
        close(); // corrupt or hostile peer
        return std::nullopt;
    }
    std::string body(len, '\0');
    if (len > 0 && !io(false, body.data(), len, read_event_)) return std::nullopt;
    return body;
}

} // namespace dvexo::worker
