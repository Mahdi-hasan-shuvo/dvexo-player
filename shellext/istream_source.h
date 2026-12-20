#pragma once
// ByteSource over a shell IStream.
//
// Threading: libmpv calls read_at()/size() from its demuxer thread. The stream given
// to IInitializeWithStream belongs to the caller's (STA) apartment, so the provider
// marshals it into the MTA of its worker thread (CoMarshalInterThreadInterfaceInStream)
// and wraps the MTA pointer here. mpv's threads never call CoInitializeEx, so they are
// implicit MTA members while the worker thread keeps the MTA alive, and may use the
// pointer. FrameGrabber serialises the calls (one shared seek pointer).
#include "core/frame_grabber.h"

#include <objidl.h>
#include <string>
#include <wrl/client.h>

namespace dvexo::shellext {

class IStreamSource final : public core::ByteSource {
public:
    explicit IStreamSource(Microsoft::WRL::ComPtr<IStream> stream);
    int64_t read_at(uint64_t offset, void* buf, uint64_t n) override;
    int64_t size() override;

    // UTF-8 file name from IStream::Stat (empty if the stream has none).
    std::string name_hint();

private:
    Microsoft::WRL::ComPtr<IStream> stream_;
};

} // namespace dvexo::shellext
