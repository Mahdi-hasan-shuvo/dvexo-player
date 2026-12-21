#include "platform/associations.h"

#include "common/strings.h"

#include <format>
#include <shellapi.h>

#include <shlobj.h>
#include <shlwapi.h>
#include <wil/com.h>
#include <wil/resource.h>

namespace dvexo::platform {
namespace {

std::wstring friendly_type_name(MediaFamily f) {
    switch (f) {
    case MediaFamily::Video:
        return L"DVEXO Video";
    case MediaFamily::Audio:
        return L"DVEXO Audio";
    case MediaFamily::Image:
        return L"DVEXO Image";
    }
    return {};
}

std::string win32_error(const char* what, LSTATUS s, const std::wstring& key) {
    return std::format("{} failed ({}) for {}", what, static_cast<long>(s), narrow(key));
}

class Writer {
public:
    explicit Writer(const RegistryTarget& t) : t_(t) {}

    // Sets a REG_SZ value; name nullptr = default value.
    Status set(const std::wstring& subkey, const wchar_t* name, const std::wstring& data) {
        const std::wstring path = t_.prefix + subkey;
        HKEY key = nullptr;
        LSTATUS s = RegCreateKeyExW(t_.root, path.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE,
                                    nullptr, &key, nullptr);
        if (s != ERROR_SUCCESS) return Error{win32_error("RegCreateKeyEx", s, path)};
        s = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()),
                           static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
        if (s != ERROR_SUCCESS) return Error{win32_error("RegSetValueEx", s, path)};
        return ok_status();
    }

    void delete_tree(const std::wstring& subkey) {
        const std::wstring path = t_.prefix + subkey;
        RegDeleteTreeW(t_.root, path.c_str());
        RegDeleteKeyW(t_.root, path.c_str());
    }

    void delete_value(const std::wstring& subkey, const wchar_t* name) {
        HKEY key = nullptr;
        const std::wstring path = t_.prefix + subkey;
        if (RegOpenKeyExW(t_.root, path.c_str(), 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
        RegDeleteValueW(key, name);
        RegCloseKey(key);
    }

    // Deletes subkey only when it has no values and no subkeys.
    void delete_if_empty(const std::wstring& subkey) {
        const std::wstring path = t_.prefix + subkey;
        HKEY key = nullptr;
        if (RegOpenKeyExW(t_.root, path.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return;
        DWORD subkeys = 0, values = 0;
        const LSTATUS s = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr,
                                           &values, nullptr, nullptr, nullptr, nullptr);
        RegCloseKey(key);
        if (s == ERROR_SUCCESS && subkeys == 0 && values == 0) RegDeleteKeyW(t_.root, path.c_str());
    }

private:
    const RegistryTarget& t_;
};

const std::wstring kClasses = L"Software\\Classes\\";
const std::wstring kRegisteredApps = L"Software\\RegisteredApplications";
const std::wstring kAppKey = L"Software\\DvexoPlayer";

void unregister_family(Writer& w, MediaFamily f) {
    const std::wstring id = prog_id(f);
    for (std::wstring_view ext : extensions(f)) {
        const std::wstring ext_key = kClasses + L"." + std::wstring(ext);
        w.delete_value(ext_key + L"\\OpenWithProgids", id.c_str());
        w.delete_if_empty(ext_key + L"\\OpenWithProgids");
        w.delete_if_empty(ext_key);
        w.delete_value(std::wstring(kCapabilitiesPath) + L"\\FileAssociations",
                       (L"." + std::wstring(ext)).c_str());
    }
    w.delete_tree(kClasses + id);
}

void notify(const RegistryTarget& t) {
    if (t.notify_shell)
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
}

} // namespace

std::wstring prog_id(MediaFamily family) {
    switch (family) {
    case MediaFamily::Video:
        return L"DvexoPlayer.Video";
    case MediaFamily::Audio:
        return L"DvexoPlayer.Audio";
    case MediaFamily::Image:
        return L"DvexoPlayer.Image";
    }
    return {};
}

Status register_app(const RegisterOptions& options, const RegistryTarget& target) {
    if (options.exe.empty() || !options.exe.is_absolute())
        return Error{"register_app: exe must be an absolute path"};
    Writer w(target);
    const std::wstring exe = options.exe.wstring();
    const std::wstring command = L"\"" + exe + L"\" \"%1\"";
    const std::wstring icon = L"\"" + exe + L"\",0";
    const std::wstring caps(kCapabilitiesPath);

    auto selected = [&](MediaFamily f) {
        for (MediaFamily s : options.families)
            if (s == f) return true;
        return false;
    };

    for (MediaFamily f : kAllFamilies)
        if (!selected(f)) unregister_family(w, f);

    for (MediaFamily f : kAllFamilies) {
        if (!selected(f)) continue;
        const std::wstring id = prog_id(f);
        const std::wstring pk = kClasses + id;
        for (auto st : {w.set(pk, nullptr, friendly_type_name(f)),
                        w.set(pk, L"FriendlyTypeName", friendly_type_name(f)),
                        w.set(pk + L"\\DefaultIcon", nullptr, icon),
                        w.set(pk + L"\\shell\\open", L"FriendlyAppName", kRegisteredAppName),
                        w.set(pk + L"\\shell\\open\\command", nullptr, command)}) {
            if (!st) return st;
        }
        for (std::wstring_view ext : extensions(f)) {
            const std::wstring dot_ext = L"." + std::wstring(ext);
            if (auto st = w.set(kClasses + dot_ext + L"\\OpenWithProgids", id.c_str(), L""); !st) return st;
            if (auto st = w.set(caps + L"\\FileAssociations", dot_ext.c_str(), id); !st) return st;
        }
    }

    for (auto st :
         {w.set(caps, L"ApplicationName", kRegisteredAppName),
          w.set(caps, L"ApplicationDescription", L"Fast, quiet player for video, audio and images."),
          w.set(caps, L"ApplicationIcon", icon),
          w.set(kRegisteredApps, kRegisteredAppName, target.prefix + caps)}) {
        if (!st) return st;
    }
    notify(target);
    return ok_status();
}

Status unregister_app(const RegistryTarget& target) {
    Writer w(target);
    for (MediaFamily f : kAllFamilies)
        unregister_family(w, f);
    w.delete_value(kRegisteredApps, kRegisteredAppName);
    w.delete_if_empty(kRegisteredApps);
    w.delete_tree(kCapabilitiesPath);
    w.delete_if_empty(kAppKey);
    notify(target);
    return ok_status();
}

bool is_registered(const std::filesystem::path& exe, const RegistryTarget& target) {
    const std::wstring want = fold_case(L"\"" + exe.wstring() + L"\" \"%1\"");
    for (MediaFamily f : kAllFamilies) {
        const std::wstring key = target.prefix + kClasses + prog_id(f) + L"\\shell\\open\\command";
        DWORD bytes = 0;
        if (RegGetValueW(target.root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS)
            continue;
        std::wstring value(bytes / sizeof(wchar_t), L'\0');
        if (RegGetValueW(target.root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, value.data(), &bytes) != ERROR_SUCCESS)
            continue;
        value.resize(std::wcslen(value.c_str()));
        if (fold_case(value) == want) return true;
    }
    return false;
}

bool open_default_apps_settings(bool per_machine) {
    // Escape the registered name for a URI query (only spaces occur in ours, but be general).
    std::wstring escaped;
    for (wchar_t c : std::wstring_view(kRegisteredAppName)) {
        if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' ||
            c == L'.' || c == L'_' || c == L'~')
            escaped += c;
        else
            escaped += std::format(L"%{:02X}", static_cast<unsigned>(c) & 0xFF);
    }
    const std::wstring uri = std::wstring(L"ms-settings:defaultapps?") +
                             (per_machine ? L"registeredAppMachine=" : L"registeredAppUser=") + escaped;
    const auto r = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return r > 32;
}

bool is_default_for(std::wstring_view ext) {
    std::wstring dot_ext = ext.starts_with(L'.') ? std::wstring(ext) : L"." + std::wstring(ext);
    auto reg = wil::CoCreateInstanceNoThrow<IApplicationAssociationRegistration>(
        CLSID_ApplicationAssociationRegistration);
    if (!reg) return false;
    wil::unique_cotaskmem_string current;
    if (FAILED(reg->QueryCurrentDefault(dot_ext.c_str(), AT_FILEEXTENSION, AL_EFFECTIVE, &current)) ||
        !current)
        return false;
    const std::wstring cur = fold_case(current.get());
    for (MediaFamily f : kAllFamilies)
        if (cur == fold_case(prog_id(f))) return true;
    return false;
}

} // namespace dvexo::platform
