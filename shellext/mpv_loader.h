#pragma once
// libmpv-2.dll is delay-loaded so thumbhost.dll itself loads in microseconds and
// Explorer pays the libmpv cost only when it actually asks for a thumbnail.
// The delay-load hook loads it by full path from thumbhost.dll's own folder with
// LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | ...): the surrogate's global
// DLL search path is never modified.

namespace dvexo::shellext {

// Resolves every libmpv import. Never throws or raises: returns false when the DLL
// (or one of its imports, e.g. vulkan-1.dll) is missing, so callers can fail with E_FAIL.
bool ensure_libmpv_loaded();

} // namespace dvexo::shellext
