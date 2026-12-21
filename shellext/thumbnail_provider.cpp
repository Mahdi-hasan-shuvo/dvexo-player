#include "thumbnail_provider.h"

#include "core/frame_grabber.h"
#include "istream_source.h"
#include "module.h"
#include "mpv_loader.h"
#include "thumbhost_ids.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <utility>

namespace dvexo::shellext {
namespace {

using Microsoft::WRL::ComPtr;

DWORD read_setting(const wchar_t* name, DWORD fallback, DWORD lo, DWORD hi) {
    DWORD v = 0, size = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_DWORD, nullptr, &v, &size) !=
        ERROR_SUCCESS) {
        return fallback;
    }
    return std::clamp(v, lo, hi);
}

// State shared between GetThumbnail and its worker thread. If GetThumbnail times out
// it abandons the job; the worker finishes (bounded by its own mpv timeouts) and the
// last reference frees this.
struct Job {
    IStream* marshaled = nullptr; // CoMarshalInterThreadInterfaceInStream output, consumed by worker
    int max_edge = 256;
    double fraction = 0.10;
    int timeout_ms = 3000;
    HANDLE done = nullptr; // manual-reset event
    HMODULE pin = nullptr; // module reference held by the worker thread

    std::mutex mu;
    HRESULT hr = E_FAIL;
    core::Frame frame;

    ~Job() {
        if (done) CloseHandle(done);
        if (marshaled) marshaled->Release(); // only if the thread never started
    }
};

void run_job(Job& job) {
    ComPtr<IStream> stream;
    IStream* m = std::exchange(job.marshaled, nullptr);
    if (FAILED(CoGetInterfaceAndReleaseStream(m, IID_PPV_ARGS(&stream)))) return;
    auto source = std::make_shared<IStreamSource>(stream);
    std::string hint = source->name_hint();

    // Leave headroom so the grabber's own timeouts fire before the caller gives up.
    core::GrabOptions opt;
    opt.max_edge = job.max_edge;
    opt.timeout_ms = std::max(300, job.timeout_ms - 200);
    opt.hwdec = false;
    auto grabber = std::make_unique<core::FrameGrabber>(opt);

    HRESULT hr = E_FAIL;
    core::Frame frame;
    if (auto p = grabber->open_source(source, hint); p.ok() && p->has_video) {
        if (auto f = grabber->grab_representative(job.fraction); f.ok()) {
            frame = std::move(f.value());
            hr = S_OK;
        }
    }
    {
        std::lock_guard lk(job.mu);
        job.hr = hr;
        job.frame = std::move(frame);
    }
    SetEvent(job.done); // the caller can return before mpv teardown below
    grabber.reset();    // joins mpv's threads; may take a moment
    source.reset();
}

DWORD WINAPI job_thread(void* param) {
    auto* holder = static_cast<std::shared_ptr<Job>*>(param);
    HMODULE pin = (*holder)->pin;
    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        run_job(**holder);
        SetEvent((*holder)->done); // no-op if run_job already signalled
        delete holder;             // releases COM pointers before CoUninitialize
        CoUninitialize();
    } else {
        SetEvent((*holder)->done);
        delete holder;
    }
    module_release();
    FreeLibraryAndExitThread(pin, 0);
}

HRESULT make_bitmap(const core::Frame& f, HBITMAP* out) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = f.width;
    bi.bmiHeader.biHeight = -f.height; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) return E_OUTOFMEMORY;
    // DIB rows are DWORD-aligned; 32 bpp rows are exactly width * 4.
    std::memcpy(bits, f.bgra.data(), static_cast<size_t>(f.stride) * static_cast<size_t>(f.height));
    *out = bmp;
    return S_OK;
}

} // namespace

ThumbnailProvider::ThumbnailProvider() {
    module_add_ref();
}
ThumbnailProvider::~ThumbnailProvider() {
    module_release();
}

IFACEMETHODIMP ThumbnailProvider::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == IID_IThumbnailProvider) {
        *ppv = static_cast<IThumbnailProvider*>(this);
    } else if (riid == IID_IInitializeWithStream) {
        *ppv = static_cast<IInitializeWithStream*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) ThumbnailProvider::AddRef() {
    return ++refs_;
}

IFACEMETHODIMP_(ULONG) ThumbnailProvider::Release() {
    ULONG r = --refs_;
    if (r == 0) delete this;
    return r;
}

IFACEMETHODIMP ThumbnailProvider::Initialize(IStream* stream, DWORD /*mode*/) {
    if (!stream) return E_INVALIDARG;
    if (stream_) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    stream_ = stream;
    return S_OK;
}

IFACEMETHODIMP ThumbnailProvider::GetThumbnail(UINT cx, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) {
    if (!bitmap || !alpha) return E_POINTER;
    *bitmap = nullptr;
    *alpha = WTSAT_UNKNOWN;
    if (!stream_) return E_UNEXPECTED;
    if (cx == 0 || cx > 4096) return E_INVALIDARG;
    if (!ensure_libmpv_loaded()) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);

    auto job = std::make_shared<Job>();
    job->max_edge = static_cast<int>(cx);
    job->fraction = read_setting(L"OffsetPercent", 10, 0, 90) / 100.0;
    job->timeout_ms = static_cast<int>(read_setting(L"TimeoutMs", 3000, 500, 10000));
    job->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!job->done) return HRESULT_FROM_WIN32(GetLastError());
    HRESULT hr = CoMarshalInterThreadInterfaceInStream(IID_IStream, stream_.Get(), &job->marshaled);
    if (FAILED(hr)) return hr;

    // Pin the DLL for the worker's lifetime: it may outlive this call (and the object).
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&job_thread),
                            &job->pin)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    auto* holder = new (std::nothrow) std::shared_ptr<Job>(job);
    if (!holder) {
        FreeLibrary(job->pin);
        return E_OUTOFMEMORY;
    }
    module_add_ref();  // DllCanUnloadNow must say no until the job, including mpv's shutdown, is over
    HANDLE th = CreateThread(nullptr, 0, job_thread, holder, 0, nullptr);
    if (!th) {
        module_release();
        FreeLibrary(job->pin);
        delete holder;
        return HRESULT_FROM_WIN32(GetLastError());
    }
    CloseHandle(th);

    // Wait while still dispatching incoming COM calls: if the stream lives in this
    // STA, the worker's reads are serviced by this thread.
    DWORD index = 0;
    hr = CoWaitForMultipleHandles(0, static_cast<DWORD>(job->timeout_ms), 1, &job->done, &index);
    if (hr == RPC_S_CALLPENDING) return HRESULT_FROM_WIN32(ERROR_TIMEOUT); // job abandoned
    if (FAILED(hr)) return hr;

    std::lock_guard lk(job->mu);
    if (FAILED(job->hr)) return job->hr;
    hr = make_bitmap(job->frame, bitmap);
    if (SUCCEEDED(hr)) *alpha = WTSAT_RGB;
    return hr;
}

} // namespace dvexo::shellext
