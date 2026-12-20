#pragma once
// Abstract decoder used by the perceptual stage, so dupes/ has no libmpv
// dependency and can be tested with synthetic frames. worker.exe implements it
// with core::FrameGrabber (MpvFrameSource).
//
// One instance is used by one thread at a time; the finder creates one per
// worker thread through a FrameSourceFactory.
#include "common/result.h"
#include "dupes/types.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace dvexo::dupes {

struct BgraImage {
    int width = 0;
    int height = 0;
    int stride = 0; // bytes per row
    std::vector<uint8_t> pixels;
};

class IFrameSource {
public:
    virtual ~IFrameSource() = default;
    // Duration (0 for stills), resolution, bitrate.
    virtual Result<MediaInfo> probe(const std::filesystem::path& file) = 0;
    // Frame at fraction 0..1 of the duration (stills: the image). Small (<= 256 px) is enough.
    virtual Result<BgraImage> frame_at_fraction(const std::filesystem::path& file, double fraction) = 0;
};

using FrameSourceFactory = std::function<std::unique_ptr<IFrameSource>()>;

} // namespace dvexo::dupes
