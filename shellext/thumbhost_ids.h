#pragma once
// Fixed identifiers of thumbhost.dll. Never change the CLSID once shipped: the
// installer, registry and Explorer's thumbnail cache key off it.
#include <guiddef.h>

namespace dvexo::shellext {

// {EB42BB51-2962-4670-9829-24D43C1D4F49}  DVEXO Player Thumbnail Provider
inline constexpr GUID kClsidThumbnailProvider = {
    0xeb42bb51, 0x2962, 0x4670, {0x98, 0x29, 0x24, 0xd4, 0x3c, 0x1d, 0x4f, 0x49}};
inline constexpr wchar_t kClsidThumbnailProviderStr[] = L"{EB42BB51-2962-4670-9829-24D43C1D4F49}";

// Shell's IThumbnailProvider handler slot under <ext>\ShellEx.
inline constexpr wchar_t kThumbnailHandlerSlot[] = L"{e357fccd-a995-4576-b01f-234630154e96}";

// Per-user settings read on every GetThumbnail call (all optional DWORDs):
//   OffsetPercent  representative frame position, % of duration (default 10, 0..90)
//   TimeoutMs      hard budget per thumbnail (default 3000, 500..10000)
inline constexpr wchar_t kSettingsKey[] = L"Software\\DvexoPlayer\\Thumbnails";

// Video extensions the DLL registers for (no leading dot).
inline constexpr const wchar_t* kVideoExtensions[] = {L"mp4", L"m4v", L"mkv",  L"webm", L"avi",
                                                      L"mov", L"wmv", L"flv",  L"ts",   L"m2ts",
                                                      L"mts", L"mpg", L"mpeg", L"3gp",  L"ogv"};

} // namespace dvexo::shellext
