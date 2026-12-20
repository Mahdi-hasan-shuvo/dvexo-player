#pragma once
// Request handlers that run as jobs on the worker's thread pool.
#include "dupes/scan_control.h"

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace dvexo::worker {

class PipeConnection;

// Writes {"v","id","event","data"}; silently ignored when the client has gone.
void send_event(PipeConnection& conn, int64_t id, std::string_view event, const nlohmann::json& data);
nlohmann::json error_data(std::string_view code, const std::string& message);

// dupes.scan / dupes.action / thumbs.seek_preview. Always ends with one result or error event.
void run_job(PipeConnection& conn, int64_t id, const std::string& type, const nlohmann::json& params,
             dupes::ScanControl& control);

} // namespace dvexo::worker
