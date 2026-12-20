// thumbhost.dll entry points: DllMain, class factory and COM exports.
#include "module.h"
#include "registration.h"
#include "thumbhost_ids.h"
#include "thumbnail_provider.h"

#include <atomic>
#include <new>
#include <string>

#include <windows.h>

namespace dvexo::shellext {
namespace {

HMODULE g_module = nullptr;        // written once in DLL_PROCESS_ATTACH
std::atomic<long> g_lock_count{0}; // live objects + IClassFactory::LockServer

class ClassFactory final : public IClassFactory {
public:
    ClassFactory() { module_add_ref(); }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG r = --refs_;
        if (r == 0) delete this;
        return r;
    }

    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* p = new (std::nothrow) ThumbnailProvider();
        if (!p) return E_OUTOFMEMORY;
        HRESULT hr = p->QueryInterface(riid, ppv);
        p->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        lock ? module_add_ref() : module_release();
        return S_OK;
    }

private:
    ~ClassFactory() { module_release(); }
    std::atomic<ULONG> refs_{1};
};

} // namespace

HMODULE module_handle() {
    return g_module;
}
void module_add_ref() {
    ++g_lock_count;
}
void module_release() {
    --g_lock_count;
}
long module_ref_count() {
    return g_lock_count.load();
}

std::wstring module_path() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD n = GetModuleFileNameW(g_module, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return {};
        if (n < buf.size()) {
            buf.resize(n);
            return buf;
        }
        if (buf.size() >= 32768) return {};
        buf.resize(buf.size() * 2);
    }
}

} // namespace dvexo::shellext

using namespace dvexo::shellext;

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (clsid != kClsidThumbnailProvider) return CLASS_E_CLASSNOTAVAILABLE;
    auto* f = new (std::nothrow) ClassFactory();
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow() {
    return module_ref_count() == 0 ? S_OK : S_FALSE;
}

// Registration is per-user only (HKCU); no admin rights needed.
STDAPI DllRegisterServer() {
    return register_per_user();
}
STDAPI DllUnregisterServer() {
    return unregister_per_user();
}

// regsvr32 /n /i:user thumbhost.dll  (and /u /n /i:user to remove).
STDAPI DllInstall(BOOL install, PCWSTR cmdline) {
    if (cmdline && *cmdline && _wcsicmp(cmdline, L"user") != 0) return E_INVALIDARG;
    return install ? register_per_user() : unregister_per_user();
}
