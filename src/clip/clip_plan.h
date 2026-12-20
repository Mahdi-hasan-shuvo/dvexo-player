#pragma once
// Pure planning logic for clip export (spec M4). No I/O except the default
// `exists` predicate of unique_output_path. The player executes the plan with mpv.
#include "common/result.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>

namespace dvexo::clip {

enum class CutMode {
    Lossless, // stream copy; start snaps to the previous keyframe
    Reencode, // precise; explicit user option, slower
};

struct CutRequest {
    double in_s = 0.0;
    double out_s = 0.0;
    double duration_s = 0.0;           // 0 when unknown (then out is not bounded)
    std::span<const double> keyframes; // video keyframe times in seconds, any order; empty = unknown
    CutMode mode = CutMode::Lossless;
};

struct CutPlan {
    CutMode mode = CutMode::Lossless;
    double start_s = 0.0; // where the output actually begins
    double end_s = 0.0;   // where the output ends (= requested out)
    double requested_in_s = 0.0;
    double snap_delta_s = 0.0;   // requested_in - start (>= 0); show it to the user when > 0
    bool snapped = false;        // start moved to an earlier keyframe
    bool keyframes_known = true; // false: mpv will snap on its own, delta unknown
    [[nodiscard]] double length_s() const { return end_s - start_s; }
};

inline constexpr double kMinClipSeconds = 0.1;
inline constexpr double kTimeEpsilon = 0.001; // 1 ms: keyframe "at" the mark

// Validates in/out and computes where a lossless cut really starts.
Result<CutPlan> plan_cut(const CutRequest& request);

// "00-01-23" (hours always present, ':' is not allowed in file names). Negative -> 0.
std::wstring file_timestamp(double seconds);

// "01:23.4" / "1:02:03.4" for UI messages (tenths, hours only when needed).
std::wstring display_timestamp(double seconds);

// "<stem> [00-01-23 – 00-02-10].<ext>" (en dash). `ext` without dot; empty keeps the
// source extension. The stem is shortened so the name stays within 255 UTF-16 units.
std::wstring clip_file_name(const std::filesystem::path& source, double in_s, double out_s,
                            std::wstring_view ext = {});

// `dir / name`, or "<name> (2).<ext>", "(3)"... until `exists` returns false.
std::filesystem::path
unique_output_path(const std::filesystem::path& dir, const std::wstring& name,
                   const std::function<bool(const std::filesystem::path&)>& exists = {});

// ----- GIF / WebP animation export bounding -------------------------------------------

enum class AnimFormat { Gif, WebP };

struct AnimLimits {
    int max_width = 640;
    double max_fps_gif = 15.0;
    double max_fps_webp = 24.0;
    double max_duration_s = 15.0;
    uint64_t max_bytes = 20ull * 1024 * 1024;
    int min_width = 160;
    double min_fps = 6.0;
};

struct AnimRequest {
    AnimFormat format = AnimFormat::Gif;
    int source_width = 0;
    int source_height = 0;
    double source_fps = 0.0; // 0 = unknown (treated as 30)
    double start_s = 0.0;
    double end_s = 0.0;
    int width = 0;    // requested; 0 = automatic
    double fps = 0.0; // requested; 0 = automatic
};

struct AnimParams {
    int width = 0;
    int height = 0; // even, aspect preserved
    double fps = 0.0;
    double start_s = 0.0;
    double duration_s = 0.0;
    uint64_t estimated_bytes = 0; // rough heuristic, see clip_plan.cpp
    bool width_limited = false;
    bool fps_limited = false;
    bool duration_limited = false;
    bool size_limited = false; // width/fps reduced further to stay under max_bytes
};

Result<AnimParams> bound_anim_export(const AnimRequest& request, const AnimLimits& limits = {});

// The size heuristic on its own (bytes), exposed for the UI's live estimate.
uint64_t estimate_anim_bytes(AnimFormat format, int width, int height, double fps, double duration_s);

} // namespace dvexo::clip
