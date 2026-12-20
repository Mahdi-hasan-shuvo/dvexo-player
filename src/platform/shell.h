#pragma once
// Small Explorer and clipboard helpers. (Recycle-bin deletion lives in src/dupes, not here.)
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include <windows.h>

namespace dvexo::platform {

// Opens the containing folder in Explorer with the file selected. COM must be initialized.
bool show_in_folder(const std::filesystem::path& file);

// Clipboard. owner may be nullptr; the clipboard is retried briefly if another app holds it open.
bool set_clipboard_text(HWND owner, std::wstring_view text);
std::optional<std::wstring> get_clipboard_text(HWND owner);

// Puts a 32-bit BGRA image (straight alpha, top-down rows of `stride` bytes) on the clipboard as
// CF_DIBV5. Windows synthesizes CF_DIB/CF_BITMAP for older consumers.
bool set_clipboard_image(HWND owner, const uint8_t* bgra, int width, int height, int stride);

} // namespace dvexo::platform
