#pragma once
#include <string>
#include <string_view>

namespace dvexo {

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view utf16);

// Locale-independent, ordinal case-insensitive comparison key (for paths/extensions).
std::wstring fold_case(std::wstring_view s);

// Lowercase extension without dot, e.g. L"mkv". Empty when none.
std::wstring extension_of(std::wstring_view path);

// "Natural" ordering: "ep2" < "ep10". Case-insensitive. Used for folder playlists.
bool natural_less(std::wstring_view a, std::wstring_view b);

} // namespace dvexo
