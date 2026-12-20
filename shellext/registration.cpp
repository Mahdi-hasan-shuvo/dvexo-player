#include "registration.h"

#include "module.h"
#include "thumbhost_ids.h"

#include <string>

#include <shlobj.h>

namespace dvexo::shellext {
namespace {

constexpr wchar_t kClasses[] = L"Software\\Classes\\";
// Where a handler that was already registered in HKCU is saved, to restore on unregister.
constexpr wchar_t kBackupKey[] = L"Software\\DvexoPlayer\\Thumbnails\\PreviousHandlers";

HRESULT set_string(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    LSTATUS s = RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(),
                                static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    return HRESULT_FROM_WIN32(s);
}

bool get_string(const std::wstring& key, const wchar_t* name, std::wstring& out) {
    wchar_t buf[256];
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &size) !=
        ERROR_SUCCESS) {
        return false;
    }
    out = buf;
    return true;
}

std::wstring handler_key(const std::wstring& base) {
    return std::wstring(kClasses) + base + L"\\ShellEx\\" + kThumbnailHandlerSlot;
}

// Both the extension key (where Windows' own handler lives, so we must override it
// there) and SystemFileAssociations (picked up when a ProgID has none).
std::wstring ext_bases(const wchar_t* ext, int which) {
    return which == 0 ? std::wstring(L".") + ext : std::wstring(L"SystemFileAssociations\\.") + ext;
}

// Deletes `key` only if it has neither subkeys nor values (never destroys user data).
void delete_if_empty(const std::wstring& key) {
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &h) != ERROR_SUCCESS) return;
    DWORD subkeys = 1, values = 1;
    LSTATUS s = RegQueryInfoKeyW(h, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr,
                                 nullptr, nullptr, nullptr);
    RegCloseKey(h);
    if (s == ERROR_SUCCESS && subkeys == 0 && values == 0) RegDeleteKeyW(HKEY_CURRENT_USER, key.c_str());
}

} // namespace

HRESULT register_per_user() {
    const std::wstring clsid_key = std::wstring(kClasses) + L"CLSID\\" + kClsidThumbnailProviderStr;
    HRESULT hr = set_string(clsid_key, nullptr, L"DVEXO Player Thumbnail Provider");
    if (SUCCEEDED(hr)) hr = set_string(clsid_key + L"\\InprocServer32", nullptr, module_path());
    if (SUCCEEDED(hr)) hr = set_string(clsid_key + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    if (FAILED(hr)) return hr;

    for (const wchar_t* ext : kVideoExtensions) {
        for (int which = 0; which < 2; ++which) {
            const std::wstring base = ext_bases(ext, which);
            const std::wstring key = handler_key(base);
            std::wstring prev;
            if (get_string(key, nullptr, prev) && _wcsicmp(prev.c_str(), kClsidThumbnailProviderStr) != 0) {
                set_string(kBackupKey, base.c_str(), prev);
            }
            hr = set_string(key, nullptr, kClsidThumbnailProviderStr);
            if (FAILED(hr)) return hr;
        }
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

HRESULT unregister_per_user() {
    for (const wchar_t* ext : kVideoExtensions) {
        for (int which = 0; which < 2; ++which) {
            const std::wstring base = ext_bases(ext, which);
            const std::wstring key = handler_key(base);
            std::wstring cur;
            if (!get_string(key, nullptr, cur) || _wcsicmp(cur.c_str(), kClsidThumbnailProviderStr) != 0) {
                continue; // not ours: leave it alone
            }
            std::wstring prev;
            if (get_string(kBackupKey, base.c_str(), prev)) {
                set_string(key, nullptr, prev);
                RegDeleteKeyValueW(HKEY_CURRENT_USER, kBackupKey, base.c_str());
            } else {
                RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
                // Remove parents left empty (ShellEx, then the extension key itself).
                delete_if_empty(std::wstring(kClasses) + base + L"\\ShellEx");
                delete_if_empty(std::wstring(kClasses) + base);
            }
        }
    }
    delete_if_empty(std::wstring(kClasses) + L"SystemFileAssociations");
    delete_if_empty(kBackupKey);
    const std::wstring clsid_key = std::wstring(kClasses) + L"CLSID\\" + kClsidThumbnailProviderStr;
    LSTATUS s = RegDeleteTreeW(HKEY_CURRENT_USER, clsid_key.c_str());
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(s);
}

} // namespace dvexo::shellext
