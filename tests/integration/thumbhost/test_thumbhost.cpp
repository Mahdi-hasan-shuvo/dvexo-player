#include "common/paths.h"
#include "common/strings.h"
#include "thumbhost_ids.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <doctest/doctest.h>
#include <filesystem>
#include <wrl/client.h>

#include <shlwapi.h>
#include <thumbcache.h>
// clang-format off
#include <windows.h>
#include <winioctl.h>  // needs windows.h first
// clang-format on

using Microsoft::WRL::ComPtr;
using namespace dvexo;
namespace fs = std::filesystem;

namespace {

fs::path samples() {
    return fs::path(widen(DVEXO_SAMPLES_DIR)).make_preferred();
}

bool have_samples() {
    bool ok = fs::exists(samples() / "h264_1080p.mp4");
    if (!ok) std::printf("[thumbhost] samples missing - run: python tools/make_samples.py\n");
    return ok;
}

struct Com {
    Com() { CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); } // like the surrogate's thread
    ~Com() { CoUninitialize(); }
};

struct Dll {
    HMODULE h = nullptr;
    using GetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    using CanUnloadFn = HRESULT(STDAPICALLTYPE*)();
    GetClassObjectFn get_class_object = nullptr;
    CanUnloadFn can_unload = nullptr;

    Dll() {
        // DVEXO_THUMBHOST_DLL lets a manual run load the DLL from another folder, to check
        // that libmpv-2.dll is found next to thumbhost.dll rather than next to the exe.
        fs::path p = paths::exe_dir() / L"thumbhost.dll";
        if (wchar_t env[1024]; GetEnvironmentVariableW(L"DVEXO_THUMBHOST_DLL", env, 1024) > 0) p = env;
        h = LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (h) {
            get_class_object = reinterpret_cast<GetClassObjectFn>(GetProcAddress(h, "DllGetClassObject"));
            can_unload = reinterpret_cast<CanUnloadFn>(GetProcAddress(h, "DllCanUnloadNow"));
        }
    }
    ~Dll() {
        if (h) FreeLibrary(h);
    }

    ComPtr<IThumbnailProvider> create() {
        ComPtr<IClassFactory> cf;
        if (FAILED(get_class_object(shellext::kClsidThumbnailProvider, IID_PPV_ARGS(&cf)))) return nullptr;
        ComPtr<IThumbnailProvider> tp;
        if (FAILED(cf->CreateInstance(nullptr, IID_PPV_ARGS(&tp)))) return nullptr;
        return tp;
    }
};

Dll& dll() {
    static Dll d;
    return d;
}

struct ThumbResult {
    HRESULT hr = E_FAIL;
    int width = 0, height = 0;
    WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
    double mean_luma = 0;
    double ms = 0;
};

ThumbResult thumbnail_from_stream(IStream* stream, UINT cx = 256) {
    ThumbResult r;
    auto tp = dll().create();
    if (!tp) return r;
    ComPtr<IInitializeWithStream> init;
    REQUIRE(SUCCEEDED(tp.As(&init)));
    REQUIRE(SUCCEEDED(init->Initialize(stream, STGM_READ)));
    HBITMAP bmp = nullptr;
    auto t0 = std::chrono::steady_clock::now();
    r.hr = tp->GetThumbnail(cx, &bmp, &r.alpha);
    r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (SUCCEEDED(r.hr)) {
        DIBSECTION ds{};
        REQUIRE(GetObjectW(bmp, sizeof ds, &ds) == sizeof ds);
        r.width = ds.dsBm.bmWidth;
        r.height = ds.dsBm.bmHeight;
        const auto* px = static_cast<const uint8_t*>(ds.dsBm.bmBits);
        int64_t sum = 0;
        int64_t n = static_cast<int64_t>(r.width) * r.height;
        for (int64_t i = 0; i < n; ++i)
            sum += (px[i * 4] * 19 + px[i * 4 + 1] * 183 + px[i * 4 + 2] * 54) >> 8;
        r.mean_luma = n ? static_cast<double>(sum) / static_cast<double>(n) : 0;
        DeleteObject(bmp);
    }
    return r;
}

ThumbResult thumbnail_for(const fs::path& file, UINT cx = 256) {
    ComPtr<IStream> stream;
    std::wstring p = paths::long_path(file);
    HRESULT hr = SHCreateStreamOnFileEx(p.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, FILE_ATTRIBUTE_NORMAL,
                                        FALSE, nullptr, &stream);
    if (FAILED(hr)) {
        ThumbResult r;
        r.hr = hr;
        return r;
    }
    return thumbnail_from_stream(stream.Get(), cx);
}

void report(const char* name, const ThumbResult& r) {
    std::printf("  %-28s hr=0x%08lx %4dx%-4d luma=%5.1f  %7.1f ms\n", name, static_cast<unsigned long>(r.hr),
                r.width, r.height, r.mean_luma, r.ms);
}

// IStream wrapper WITHOUT the free-threaded marshaler: calls from other apartments are
// marshalled back to the creating STA, like a stream handed over by the shell.
class StaStream : public IStream {
public:
    explicit StaStream(ComPtr<IStream> inner) : inner_(std::move(inner)) {}
    virtual ~StaStream() = default;
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IStream || riid == IID_ISequentialStream) {
            *ppv = static_cast<IStream*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG r = --refs_;
        if (!r) delete this;
        return r;
    }
    IFACEMETHODIMP Read(void* pv, ULONG cb, ULONG* read) override {
        ++reads;
        return inner_->Read(pv, cb, read);
    }
    IFACEMETHODIMP Write(const void*, ULONG, ULONG*) override { return STG_E_ACCESSDENIED; }
    IFACEMETHODIMP Seek(LARGE_INTEGER m, DWORD o, ULARGE_INTEGER* n) override {
        return inner_->Seek(m, o, n);
    }
    IFACEMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    IFACEMETHODIMP CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override {
        return E_NOTIMPL;
    }
    IFACEMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    IFACEMETHODIMP Revert() override { return E_NOTIMPL; }
    IFACEMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    IFACEMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    IFACEMETHODIMP Stat(STATSTG* st, DWORD flag) override { return inner_->Stat(st, flag); }
    IFACEMETHODIMP Clone(IStream**) override { return E_NOTIMPL; }
    std::atomic<int> reads{0};

protected:
    ComPtr<IStream> inner_;
    std::atomic<ULONG> refs_{1};
};

// Agile stream whose Read() blocks until released: simulates a dead network share.
class HangingStream final : public StaStream {
public:
    HangingStream(ComPtr<IStream> inner, HANDLE release) : StaStream(std::move(inner)), release_(release) {
        CoCreateFreeThreadedMarshaler(static_cast<IStream*>(this), &ftm_);
    }
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IMarshal && ftm_) return ftm_->QueryInterface(riid, ppv);
        return StaStream::QueryInterface(riid, ppv);
    }
    IFACEMETHODIMP Read(void* pv, ULONG cb, ULONG* read) override {
        if (++reads > 1) WaitForSingleObject(release_, INFINITE); // let the header through, then hang
        return inner_->Read(pv, cb, read);
    }

private:
    HANDLE release_;
    ComPtr<IUnknown> ftm_;
};

ComPtr<IStream> file_stream(const fs::path& p) {
    ComPtr<IStream> s;
    SHCreateStreamOnFileEx(paths::long_path(p).c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr,
                           &s);
    return s;
}

} // namespace

TEST_CASE("thumbhost.dll loads and exposes the class") {
    Com com;
    REQUIRE_MESSAGE(dll().h != nullptr, "thumbhost.dll not found next to the test exe");
    REQUIRE(dll().get_class_object);
    REQUIRE(dll().can_unload);
    ComPtr<IClassFactory> cf;
    CHECK(dll().get_class_object(GUID_NULL, IID_PPV_ARGS(&cf)) == CLASS_E_CLASSNOTAVAILABLE);
    auto tp = dll().create();
    REQUIRE(tp);
    HBITMAP bmp = nullptr;
    WTS_ALPHATYPE a{};
    CHECK(tp->GetThumbnail(256, &bmp, &a) == E_UNEXPECTED); // not initialised
}

TEST_CASE("thumbnails for valid videos") {
    if (!have_samples()) return;
    Com com;
    std::printf("[thumbhost] per-thumbnail times (cx=256):\n");
    fs::path long_file = samples();
    for (int i = 0; i < 4; ++i)
        long_file /= L"long_" + std::wstring(60, L'd') + L"_" + std::to_wstring(i);
    long_file /= L"long_path_video_" + std::wstring(20, L'x') + L".webm";

    struct Case {
        const char* label;
        fs::path path;
        int w, h;
    };
    const Case cases[] = {
        {"h264_1080p.mp4", samples() / "h264_1080p.mp4", 256, 144},
        {"hevc_720p.mkv", samples() / "hevc_720p.mkv", 256, 144},
        {"vp9_480p.webm", samples() / "vp9_480p.webm", 256, 144},
        {"black_start.mp4 (portrait)", samples() / "black_start.mp4", 144, 256},
        {"bangla name", samples() / L"\u09AC\u09BE\u0982\u09B2\u09BE \u09AD\u09BF\u09A1\u09BF\u0993.mp4", 256,
         144},
        {"long path (>260)", long_file, 256, 144},
        {"still.png", samples() / "still.png", 256, 144},
    };
    for (const Case& c : cases) {
        CAPTURE(c.label);
        ThumbResult r = thumbnail_for(c.path);
        report(c.label, r);
        CHECK(r.hr == S_OK);
        CHECK(r.width == c.w);
        CHECK(r.height == c.h);
        CHECK(r.alpha == WTSAT_RGB);
        CHECK(r.mean_luma > 30); // representative frame, not the black opening
        CHECK(r.ms < 3000);
    }
    // Larger request (Explorer "extra large icons").
    ThumbResult big = thumbnail_for(samples() / "h264_1080p.mp4", 1024);
    report("h264 cx=1024", big);
    CHECK(big.width == 1024);
    CHECK(big.height == 576);
}

TEST_CASE("bad files fail in bounded time without crashing") {
    if (!have_samples()) return;
    Com com;
    // Sparse 4 GB file of zeros (no disk space used), deleted afterwards.
    fs::path huge = samples() / "huge_sparse_4gb.mp4";
    {
        HANDLE h = CreateFileW(huge.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        REQUIRE(h != INVALID_HANDLE_VALUE);
        DWORD ret = 0;
        DeviceIoControl(h, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &ret, nullptr);
        LARGE_INTEGER sz{};
        sz.QuadPart = 4LL << 30;
        REQUIRE(SetFilePointerEx(h, sz, nullptr, FILE_BEGIN));
        REQUIRE(SetEndOfFile(h));
        CloseHandle(h);
    }
    std::printf("[thumbhost] bad inputs:\n");
    for (auto name : {L"zero_byte.mp4", L"corrupt_random.mp4", L"corrupt_header.mkv",
                      L"corrupt_truncated.mp4", L"audio_only.m4a", L"huge_sparse_4gb.mp4"}) {
        CAPTURE(narrow(name));
        ThumbResult r = thumbnail_for(samples() / name);
        report(narrow(name).c_str(), r);
        CHECK(r.ms < 5000);
        if (std::wstring(name) != L"corrupt_truncated.mp4") CHECK(FAILED(r.hr));
    }
    std::error_code ec;
    fs::remove(huge, ec);
    CHECK_FALSE(fs::exists(huge));
}

TEST_CASE("stream owned by the caller's STA (marshalled reads)") {
    if (!have_samples()) return;
    Com com;
    auto inner = file_stream(samples() / "vp9_480p.webm");
    REQUIRE(inner);
    auto* s = new StaStream(inner);
    ThumbResult r = thumbnail_from_stream(s);
    report("vp9 via STA-bound stream", r);
    CHECK(r.hr == S_OK);
    CHECK(s->reads > 0);
    s->Release();
}

TEST_CASE("hanging stream: GetThumbnail returns at the timeout") {
    if (!have_samples()) return;
    Com com;
    auto inner = file_stream(samples() / "h264_1080p.mp4");
    REQUIRE(inner);
    HANDLE release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    auto* s = new HangingStream(inner, release);
    ThumbResult r = thumbnail_from_stream(s);
    report("hanging stream", r);
    CHECK(FAILED(r.hr));
    CHECK(r.ms < 3600); // default budget 3000 ms
    CHECK(r.ms > 2500);
    CHECK(dll().can_unload() == S_FALSE); // the abandoned job is still running
    // Unblock the abandoned worker so it can tear down (in Explorer the read would
    // eventually fail or the surrogate would be recycled).
    SetEvent(release);
    s->Release();
    for (int i = 0; i < 100 && dll().can_unload() != S_OK; ++i)
        Sleep(50);
    CloseHandle(release);
}

TEST_CASE("DllCanUnloadNow once everything is released") {
    Com com;
    CHECK(dll().can_unload() == S_OK);
}
