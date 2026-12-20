#pragma once
// Framed, overlapped named-pipe I/O used by both ends of the worker protocol.
// One reader thread + any number of writer threads (writes are serialised).
// close() wakes a blocked read/write from any thread.
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include <windows.h>

namespace dvexo::worker {

class PipeConnection {
public:
    explicit PipeConnection(HANDLE pipe); // takes ownership; handle must be FILE_FLAG_OVERLAPPED
    ~PipeConnection();
    PipeConnection(const PipeConnection&) = delete;
    PipeConnection& operator=(const PipeConnection&) = delete;

    // Sends one framed message. False when the pipe is closed or broken.
    bool write(std::string_view payload);
    // Next framed message, or nullopt when the peer disconnected or close() was called.
    std::optional<std::string> read();
    // Cancels pending I/O; later calls fail fast. The handle is closed by the destructor.
    void close();
    [[nodiscard]] bool closed() const;
    HANDLE handle() const { return pipe_; }

private:
    bool io(bool is_write, void* buf, DWORD n, HANDLE event);

    HANDLE pipe_;
    HANDLE stop_ = nullptr;
    HANDLE read_event_ = nullptr;
    HANDLE write_event_ = nullptr;
    std::mutex write_mu_;
};

} // namespace dvexo::worker
