#pragma once
// Pure language-tag helpers for OCR: matching requested tags to installed
// recognizers and building install instructions. No Windows dependencies.
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace dvexo::ocr {

// Primary subtag, lowercased: "bn-BD" -> "bn", "zh-Hans-CN" -> "zh".
std::wstring primary_subtag(std::wstring_view tag);

// Best installed tag for one requested tag: exact (case-insensitive) match first,
// then same primary subtag ("en" or "en-GB" -> "en-US"). nullopt when none.
std::optional<std::wstring> match_language(std::wstring_view requested,
                                           std::span<const std::wstring> installed);

// Multi-line, user-facing steps to add the Windows OCR pack for `tag`.
// For Bangla it also says that Windows may offer no OCR pack and points to the
// optional Tesseract pack.
std::wstring install_steps(std::wstring_view tag);

// Capability name pattern for PowerShell, e.g. "Language.OCR~~~bn-BD~0.0.1.0".
std::wstring capability_name(std::wstring_view full_tag);

} // namespace dvexo::ocr
