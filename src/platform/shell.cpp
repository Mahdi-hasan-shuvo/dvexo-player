#include "platform/shell.h"

#include <cstring>

#include <shlobj.h>

namespace dvexo::platform {
namespace {

bool open_clipboard(HWND owner) {
    for (int i = 0; i < 10; ++i) {
        if (OpenClipboard(owner)) return true;
        Sleep(10); // another process has it open (clipboard managers, RDP)
    }
    return false;
}

// Hands `mem` to the clipboard. On failure frees it.
bool put(UINT format, HGLOBAL mem) {
    if (SetClipboardData(format, mem)) return true;
    GlobalFree(mem);
    return false;
}

} // namespace

bool show_in_folder(const std::filesystem::path& file) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(file.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl) return false;
    const HRESULT hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
    CoTaskMemFree(pidl);
    return SUCCEEDED(hr);
}

bool set_clipboard_text(HWND owner, std::wstring_view text) {
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) return false;
    auto* p = static_cast<wchar_t*>(GlobalLock(mem));
    if (!p) {
        GlobalFree(mem);
        return false;
    }
    if (!text.empty()) std::memcpy(p, text.data(), text.size() * sizeof(wchar_t));
    p[text.size()] = L'\0';
    GlobalUnlock(mem);

    if (!open_clipboard(owner)) {
        GlobalFree(mem);
        return false;
    }
    EmptyClipboard();
    const bool ok = put(CF_UNICODETEXT, mem);
    CloseClipboard();
    return ok;
}

std::optional<std::wstring> get_clipboard_text(HWND owner) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !open_clipboard(owner)) return std::nullopt;
    std::optional<std::wstring> out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            const size_t max_chars = GlobalSize(h) / sizeof(wchar_t);
            out = std::wstring(p, wcsnlen(p, max_chars));
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

bool set_clipboard_image(HWND owner, const uint8_t* bgra, int width, int height, int stride) {
    if (!bgra || width <= 0 || height <= 0 || stride < width * 4) return false;
    const size_t row = static_cast<size_t>(width) * 4;
    const size_t pixels = row * static_cast<size_t>(height);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPV5HEADER) + pixels);
    if (!mem) return false;
    auto* base = static_cast<uint8_t*>(GlobalLock(mem));
    if (!base) {
        GlobalFree(mem);
        return false;
    }
    BITMAPV5HEADER h{};
    h.bV5Size = sizeof(h);
    h.bV5Width = width;
    h.bV5Height = height; // bottom-up: the most widely understood layout for clipboard DIBs
    h.bV5Planes = 1;
    h.bV5BitCount = 32;
    h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = 0x00FF0000;
    h.bV5GreenMask = 0x0000FF00;
    h.bV5BlueMask = 0x000000FF;
    h.bV5AlphaMask = 0xFF000000;
    h.bV5CSType = LCS_sRGB;
    h.bV5Intent = LCS_GM_IMAGES;
    h.bV5SizeImage = static_cast<DWORD>(pixels);
    std::memcpy(base, &h, sizeof(h));
    uint8_t* dst = base + sizeof(h);
    for (int y = 0; y < height; ++y)
        std::memcpy(dst + row * static_cast<size_t>(height - 1 - y), bgra + static_cast<size_t>(stride) * y,
                    row);
    GlobalUnlock(mem);

    if (!open_clipboard(owner)) {
        GlobalFree(mem);
        return false;
    }
    EmptyClipboard();
    const bool ok = put(CF_DIBV5, mem);
    CloseClipboard();
    return ok;
}

} // namespace dvexo::platform
