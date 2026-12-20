#pragma once
// Canonical extension lists for video, audio and image files. Used by the player (what to open,
// folder playlists), the duplicate finder and association registration. installer/file_types.txt
// holds the same lists for the installer; a unit test keeps the two identical.
#include <array>
#include <optional>
#include <span>
#include <string_view>

namespace dvexo::platform {

enum class MediaFamily { Video, Audio, Image };

inline constexpr std::array<std::wstring_view, 20> kVideoExtensions{
    L"mp4", L"m4v", L"mkv",  L"webm", L"avi", L"mov", L"wmv", L"flv",  L"ts",  L"m2ts",
    L"mts", L"mpg", L"mpeg", L"vob",  L"3gp", L"ogv", L"rm",  L"rmvb", L"asf", L"divx"};

inline constexpr std::array<std::wstring_view, 14> kAudioExtensions{L"mp3",  L"flac", L"wav", L"m4a",  L"aac",
                                                                    L"ogg",  L"opus", L"wma", L"alac", L"ape",
                                                                    L"aiff", L"aif",  L"wv",  L"mka"};

inline constexpr std::array<std::wstring_view, 13> kImageExtensions{
    L"jpg",  L"jpeg", L"png",  L"gif",  L"bmp", L"webp", L"tif",
    L"tiff", L"heic", L"heif", L"avif", L"ico", L"jxr"};

inline constexpr std::array<MediaFamily, 3> kAllFamilies{MediaFamily::Video, MediaFamily::Audio,
                                                         MediaFamily::Image};

std::span<const std::wstring_view> extensions(MediaFamily family);

// Lowercase family key as used in installer/file_types.txt: "video", "audio", "image".
std::wstring_view family_key(MediaFamily family);

// Family for an extension ("mkv", ".MKV") or a full path ("C:\\a\\b.mkv"). Case-insensitive.
std::optional<MediaFamily> family_of(std::wstring_view ext_or_path);

inline bool is_media_file(std::wstring_view path) {
    return family_of(path).has_value();
}

} // namespace dvexo::platform
