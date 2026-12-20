#pragma once
// Player <-> worker.exe protocol (shared by worker.exe and dvexo_worker_client).
//
// Transport: named pipe \\.\pipe\dvexo-worker-<user SID>, byte mode, local only
// (PIPE_REJECT_REMOTE_CLIENTS), DACL = current user + SYSTEM. The client checks that
// the pipe's server process is the worker.exe it expects (anti-squatting).
// Framing: 4-byte little-endian payload length, then UTF-8 JSON. Max 64 MiB.
//
// Request (client -> worker):
//   {"v":1, "id":<int64, unique per connection>, "type":"<type>", "params":{...}}
// Event (worker -> client):
//   {"v":1, "id":<request id>, "event":"progress"|"result"|"error", "data":{...}}
// Every request ends with exactly one "result" or "error" event. Long jobs
// (dupes.scan) send "progress" events before that. Error data: {"code","message"}.
//
// Types (params -> result data), all paths UTF-8:
//   ping            {}                         -> {"pid", "version", "jobs"}
//   shutdown        {}                         -> {}            (worker exits after replying)
//   dupes.scan      see worker/README.md       -> {"groups", "skipped", "stats", "cancelled"}
//   dupes.cancel    {"job":<scan request id>}  -> {"found":bool}
//   dupes.pause     {"job":<id>}               -> {"found":bool}
//   dupes.resume    {"job":<id>}               -> {"found":bool}
//   dupes.action    {"action":"recycle"|"move", "paths":[...], "dest":"<folder, move only>"}
//                                              -> {"results":[{"path","ok","error","destination"}], "log"}
//   thumbs.seek_preview {"path", "time":<s>, "max_edge":<px, default 160>}
//                                              -> {"file":"<.bmp in cache>", "width", "height"}
#include <cstdint>
#include <string>
#include <string_view>

namespace dvexo::worker {

inline constexpr int kProtocolVersion = 1;
inline constexpr uint32_t kMaxMessageBytes = 64u << 20;

namespace req {
inline constexpr std::string_view kPing = "ping";
inline constexpr std::string_view kShutdown = "shutdown";
inline constexpr std::string_view kDupesScan = "dupes.scan";
inline constexpr std::string_view kDupesCancel = "dupes.cancel";
inline constexpr std::string_view kDupesPause = "dupes.pause";
inline constexpr std::string_view kDupesResume = "dupes.resume";
inline constexpr std::string_view kDupesAction = "dupes.action";
inline constexpr std::string_view kSeekPreview = "thumbs.seek_preview";
} // namespace req

namespace evt {
inline constexpr std::string_view kProgress = "progress";
inline constexpr std::string_view kResult = "result";
inline constexpr std::string_view kError = "error";
} // namespace evt

// Error codes in error events.
namespace err {
inline constexpr std::string_view kBadRequest = "bad_request";
inline constexpr std::string_view kUnknownType = "unknown_type";
inline constexpr std::string_view kVersion = "version_mismatch";
inline constexpr std::string_view kFailed = "failed";
inline constexpr std::string_view kUnsupported = "unsupported";
inline constexpr std::string_view kDisconnected = "worker_disconnected"; // synthesised by the client
} // namespace err

// \\.\pipe\dvexo-worker-<SID of the current user> (falls back to the session id).
std::wstring default_pipe_name();

// Hex string of the current user's SID, e.g. "S-1-5-21-...". Empty on failure.
std::wstring current_user_sid();

} // namespace dvexo::worker
