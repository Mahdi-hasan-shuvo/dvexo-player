#pragma once
// Internal WIC helpers shared by the imageview translation units. Not a public header.
#include "common/result.h"

#include <filesystem>
#include <optional>
#include <propidl.h>
#include <string>
#include <wincodec.h>

#include <wil/com.h>
#include <windows.h>

namespace dvexo::imageview::detail {

// WIC factory, or an Error (e.g. COM not initialized on this thread).
Result<wil::com_ptr<IWICImagingFactory>> factory();
Error hr_error(const char* what, HRESULT hr);

Result<wil::com_ptr<IWICBitmapDecoder>> open_decoder(IWICImagingFactory* f,
                                                     const std::filesystem::path& path);

// Typed metadata reads; nullopt when the query is absent or of another type.
std::optional<PROPVARIANT> query(IWICMetadataQueryReader* r, const wchar_t* name); // caller clears
std::optional<uint32_t> query_uint(IWICMetadataQueryReader* r, const wchar_t* name);

int read_orientation(IWICBitmapFrameDecode* frame); // 1..8, 1 when absent

std::wstring decoder_friendly_name(IWICBitmapDecoder* d);
std::wstring decoder_mime_types(IWICBitmapDecoder* d);
bool is_gif(IWICBitmapDecoder* d);

} // namespace dvexo::imageview::detail
