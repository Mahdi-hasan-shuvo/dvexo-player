#include "platform/file_types.h"

#include "common/strings.h"

#include <algorithm>

namespace dvexo::platform {

std::span<const std::wstring_view> extensions(MediaFamily family) {
    switch (family) {
    case MediaFamily::Video:
        return kVideoExtensions;
    case MediaFamily::Audio:
        return kAudioExtensions;
    case MediaFamily::Image:
        return kImageExtensions;
    }
    return {};
}

std::wstring_view family_key(MediaFamily family) {
    switch (family) {
    case MediaFamily::Video:
        return L"video";
    case MediaFamily::Audio:
        return L"audio";
    case MediaFamily::Image:
        return L"image";
    }
    return {};
}

std::optional<MediaFamily> family_of(std::wstring_view ext_or_path) {
    // A bare "mkv" has no dot; give it one so extension_of() treats it like ".mkv".
    const bool bare = ext_or_path.find_first_of(L"\\/:.") == std::wstring_view::npos;
    const std::wstring ext =
        bare ? extension_of(L"." + std::wstring(ext_or_path)) : extension_of(ext_or_path);
    if (ext.empty()) return std::nullopt;
    for (MediaFamily f : kAllFamilies) {
        const auto list = extensions(f);
        if (std::find(list.begin(), list.end(), std::wstring_view(ext)) != list.end()) return f;
    }
    return std::nullopt;
}

} // namespace dvexo::platform
