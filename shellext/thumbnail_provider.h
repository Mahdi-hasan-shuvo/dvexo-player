#pragma once
// IThumbnailProvider + IInitializeWithStream for video files.
//
// Stream-based initialisation is what Windows recommends: it is the only mode that
// works with process isolation (the default; DisableProcessIsolation is never set),
// so a crash or hang in decoding kills the dllhost.exe surrogate, never Explorer.
#include <atomic>
#include <wrl/client.h>

#include <propsys.h>
#include <shobjidl.h>
#include <thumbcache.h>

namespace dvexo::shellext {

class ThumbnailProvider final : public IThumbnailProvider, public IInitializeWithStream {
public:
    ThumbnailProvider();

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IInitializeWithStream
    IFACEMETHODIMP Initialize(IStream* stream, DWORD mode) override;

    // IThumbnailProvider
    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) override;

private:
    ~ThumbnailProvider();
    std::atomic<ULONG> refs_{1};
    Microsoft::WRL::ComPtr<IStream> stream_;
};

} // namespace dvexo::shellext
