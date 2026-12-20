#include "dupes/media_kind.h"

#include "common/strings.h"

#include <array>

namespace dvexo::dupes {
namespace {

constexpr std::array<std::wstring_view, 30> kVideo = {
    L"mp4",  L"m4v",  L"mkv", L"webm", L"avi", L"mov", L"wmv", L"flv",  L"mpg",  L"mpeg",
    L"m2ts", L"mts",  L"ts",  L"vob",  L"3gp", L"3g2", L"ogv", L"asf",  L"divx", L"f4v",
    L"rm",   L"rmvb", L"mxf", L"dv",   L"m2v", L"mpv", L"y4m", L"hevc", L"h264", L"av1"};
constexpr std::array<std::wstring_view, 16> kImage = {L"jpg",  L"jpeg", L"png",  L"gif",  L"bmp",  L"webp",
                                                      L"tif",  L"tiff", L"heic", L"heif", L"avif", L"jxl",
                                                      L"jfif", L"ico",  L"tga",  L"dds"};
constexpr std::array<std::wstring_view, 18> kAudio = {L"mp3", L"flac", L"wav", L"m4a",  L"aac",  L"ogg",
                                                      L"oga", L"opus", L"wma", L"alac", L"aiff", L"aif",
                                                      L"ape", L"wv",   L"mka", L"ac3",  L"dts",  L"mid"};

template <size_t N> bool contains(const std::array<std::wstring_view, N>& a, std::wstring_view v) {
    for (auto e : a)
        if (e == v) return true;
    return false;
}

} // namespace

MediaKind kind_from_extension(std::wstring_view ext) {
    if (contains(kVideo, ext)) return MediaKind::Video;
    if (contains(kImage, ext)) return MediaKind::Image;
    if (contains(kAudio, ext)) return MediaKind::Audio;
    return MediaKind::Other;
}

MediaKind kind_of_path(std::wstring_view path) {
    return kind_from_extension(extension_of(path));
}

const char* to_string(MediaKind kind) {
    switch (kind) {
    case MediaKind::Video:
        return "video";
    case MediaKind::Image:
        return "image";
    case MediaKind::Audio:
        return "audio";
    default:
        return "other";
    }
}

const char* to_string(MatchKind kind) {
    switch (kind) {
    case MatchKind::SimilarVideo:
        return "similar_video";
    case MatchKind::SimilarImage:
        return "similar_image";
    default:
        return "exact";
    }
}

std::string to_hex(const Hash128& h) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(32, '0');
    for (int i = 0; i < 16; ++i) {
        out[static_cast<size_t>(15 - i)] = kDigits[(h.hi >> (i * 4)) & 0xF];
        out[static_cast<size_t>(31 - i)] = kDigits[(h.lo >> (i * 4)) & 0xF];
    }
    return out;
}

} // namespace dvexo::dupes
