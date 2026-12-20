#include "ocr/ocr_languages.h"

#include <cwctype>

namespace dvexo::ocr {
namespace {

std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    for (auto& c : out)
        c = static_cast<wchar_t>(std::towlower(c));
    return out;
}

// "bn" alone is ambiguous for the capability name; Windows uses region tags.
std::wstring full_tag_for(std::wstring_view tag) {
    std::wstring l = lower(tag);
    if (l == L"bn") return L"bn-BD";
    if (l == L"en") return L"en-US";
    return std::wstring(tag);
}

} // namespace

std::wstring primary_subtag(std::wstring_view tag) {
    size_t dash = tag.find_first_of(L"-_");
    return lower(tag.substr(0, dash));
}

std::optional<std::wstring> match_language(std::wstring_view requested,
                                           std::span<const std::wstring> installed) {
    if (requested.empty()) return std::nullopt;
    const std::wstring req = lower(requested);
    for (const auto& t : installed)
        if (lower(t) == req) return t;
    const std::wstring prim = primary_subtag(requested);
    for (const auto& t : installed)
        if (primary_subtag(t) == prim) return t;
    return std::nullopt;
}

std::wstring capability_name(std::wstring_view full_tag) {
    return L"Language.OCR~~~" + std::wstring(full_tag) + L"~0.0.1.0";
}

std::wstring install_steps(std::wstring_view tag) {
    const std::wstring full = full_tag_for(tag);
    const std::wstring prim = primary_subtag(tag);
    std::wstring s;
    s += L"Text recognition for \"" + std::wstring(tag) + L"\" is not installed.\n\n";
    s += L"Option 1 - Windows Settings:\n";
    s += L"  Settings > Time & language > Language & region > Add a language,\n";
    s += L"  choose the language, and make sure \"Optical character recognition\" is\n";
    s += L"  ticked under optional language features. Restart DVEXO Player afterwards.\n\n";
    s += L"Option 2 - PowerShell (run as Administrator):\n";
    s += L"  Get-WindowsCapability -Online | Where-Object Name -like 'Language.OCR*" + prim + L"*'\n";
    s += L"  Add-WindowsCapability -Online -Name \"" + capability_name(full) + L"\"\n";
    s += L"  If the first command lists nothing, Windows has no OCR pack for this language.\n";
    if (prim == L"bn") {
        s += L"\nNote: Windows OCR does not currently list Bangla among its recognizer\n";
        s += L"languages. Use the optional Tesseract language pack (English + Bangla)\n";
        s += L"from Settings > Text capture instead.\n";
    }
    return s;
}

} // namespace dvexo::ocr
