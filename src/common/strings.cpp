#include "common/strings.h"

#include <windows.h>

namespace dvexo {

std::wstring widen(std::string_view utf8) {
    if (utf8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

std::string narrow(std::wstring_view utf16) {
    if (utf16.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, utf16.data(), static_cast<int>(utf16.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, utf16.data(), static_cast<int>(utf16.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

std::wstring fold_case(std::wstring_view s) {
    std::wstring out(s);
    if (!out.empty()) {
        // LCMapStringEx with LCMAP_UPPERCASE | LINGUISTIC_CASING is what NTFS-like compares use.
        int n = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, s.data(), static_cast<int>(s.size()),
                              out.data(), static_cast<int>(out.size()), nullptr, nullptr, 0);
        out.resize(static_cast<size_t>(n));
    }
    return out;
}

std::wstring extension_of(std::wstring_view path) {
    size_t slash = path.find_last_of(L"\\/");
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring_view::npos || (slash != std::wstring_view::npos && dot < slash)) return {};
    std::wstring ext(path.substr(dot + 1));
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext;
}

bool natural_less(std::wstring_view a, std::wstring_view b) {
    // CompareStringEx with SORT_DIGITSASNUMBERS gives Explorer-like ordering.
    int r = CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.data(),
                            static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), nullptr, nullptr,
                            0);
    return r == CSTR_LESS_THAN;
}

} // namespace dvexo
