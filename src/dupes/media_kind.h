#pragma once
// Extension -> media family ("extension family" used for grouping and type toggles).
#include "dupes/types.h"

#include <string_view>

namespace dvexo::dupes {

// `ext` is lowercase, without the dot (see common/strings.h extension_of()).
MediaKind kind_from_extension(std::wstring_view ext);

MediaKind kind_of_path(std::wstring_view path);

} // namespace dvexo::dupes
