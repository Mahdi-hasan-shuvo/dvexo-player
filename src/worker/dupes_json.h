#pragma once
// JSON <-> dupes types for the worker protocol (shapes documented in README.md).
#include "dupes/actions.h"
#include "dupes/duplicate_finder.h"

#include <nlohmann/json.hpp>

namespace dvexo::worker {

struct ScanParams {
    dupes::FinderOptions finder;
    std::filesystem::path cache_path; // empty: dupes::MediaCache::default_path()
    bool use_cache = true;
    int decode_timeout_ms = 4000;
    bool exact_seek = true;
};

// Throws nlohmann::json::exception / std::invalid_argument on malformed input.
ScanParams scan_params_from_json(const nlohmann::json& p);

nlohmann::json to_json(const dupes::Progress& p);
nlohmann::json to_json(const dupes::FinderResult& r);
nlohmann::json to_json(const std::vector<dupes::ActionResult>& r);

// FILETIME (100 ns since 1601) -> Unix milliseconds.
int64_t filetime_to_unix_ms(int64_t ft);

} // namespace dvexo::worker
