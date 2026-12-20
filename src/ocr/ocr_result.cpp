#include "ocr/ocr_types.h"

#include <cwctype>

namespace dvexo::ocr {

std::wstring OcrResult::text() const {
    std::wstring out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out += L'\n';
        out += lines[i].text;
    }
    return out;
}

std::wstring OcrResult::one_line() const {
    std::wstring out;
    bool pending_space = false;
    for (const auto& line : lines) {
        pending_space = !out.empty();
        for (wchar_t c : line.text) {
            if (std::iswspace(c)) {
                pending_space = !out.empty();
                continue;
            }
            if (pending_space) out += L' ';
            pending_space = false;
            out += c;
        }
    }
    return out;
}

} // namespace dvexo::ocr
