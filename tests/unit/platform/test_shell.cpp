// Clipboard tests touch the real clipboard. They save the current text (if any) and put it back.
// Set DVEXO_SKIP_CLIPBOARD_TESTS=1 to skip them (CI, remote sessions).
#include "platform/shell.h"

#include <cstdlib>
#include <doctest/doctest.h>
#include <vector>

using namespace dvexo::platform;

namespace {

bool skip_clipboard() {
    char* v = nullptr;
    size_t n = 0;
    _dupenv_s(&v, &n, "DVEXO_SKIP_CLIPBOARD_TESTS");
    const bool skip = v && v[0] == '1';
    std::free(v);
    return skip;
}

struct ClipboardRestore {
    std::optional<std::wstring> saved = get_clipboard_text(nullptr);
    ~ClipboardRestore() {
        if (saved) set_clipboard_text(nullptr, *saved);
    }
};

} // namespace

TEST_CASE("clipboard text round-trips Bangla" * doctest::skip(skip_clipboard())) {
    ClipboardRestore restore;
    const std::wstring text = L"\u0986\u09ae\u09be\u09b0 \u09b8\u09cb\u09a8\u09be\u09b0 "
                              L"\u09ac\u09be\u0982\u09b2\u09be \u2014 DVEXO";
    REQUIRE(set_clipboard_text(nullptr, text));
    CHECK(get_clipboard_text(nullptr) == text);
    REQUIRE(set_clipboard_text(nullptr, L""));
    CHECK(get_clipboard_text(nullptr) == std::wstring());
}

TEST_CASE("clipboard image is stored as CF_DIBV5 bottom-up" * doctest::skip(skip_clipboard())) {
    ClipboardRestore restore;
    const int w = 3, h = 2, stride = 16; // padded stride
    std::vector<uint8_t> px(static_cast<size_t>(stride) * h, 0);
    px[0] = 0x11;          // top-left blue
    px[stride + 0] = 0x22; // bottom-left blue
    REQUIRE(set_clipboard_image(nullptr, px.data(), w, h, stride));
    REQUIRE(IsClipboardFormatAvailable(CF_DIBV5));
    REQUIRE(OpenClipboard(nullptr));
    HANDLE data = GetClipboardData(CF_DIBV5);
    REQUIRE(data);
    const auto* hdr = static_cast<const BITMAPV5HEADER*>(GlobalLock(data));
    REQUIRE(hdr);
    CHECK(hdr->bV5Width == w);
    CHECK(hdr->bV5Height == h);
    const auto* bits = reinterpret_cast<const uint8_t*>(hdr) + hdr->bV5Size;
    CHECK(bits[0] == 0x22);         // first stored row is the bottom row
    CHECK(bits[w * 4 + 0] == 0x11); // rows are packed (no source padding)
    GlobalUnlock(data);
    CloseClipboard();
}

TEST_CASE("clipboard image rejects bad input") {
    uint8_t px[4]{};
    CHECK_FALSE(set_clipboard_image(nullptr, nullptr, 1, 1, 4));
    CHECK_FALSE(set_clipboard_image(nullptr, px, 0, 1, 4));
    CHECK_FALSE(set_clipboard_image(nullptr, px, 2, 1, 4)); // stride too small
}
