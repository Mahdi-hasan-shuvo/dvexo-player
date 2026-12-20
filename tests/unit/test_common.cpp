#include "common/paths.h"
#include "common/strings.h"

#include <doctest/doctest.h>

using namespace dvexo;

TEST_CASE("utf8 round-trips Bangla") {
    const std::string bn = "\xe0\xa6\xac\xe0\xa6\xbe\xe0\xa6\x82\xe0\xa6\xb2\xe0\xa6\xbe.mkv";  // বাংলা.mkv
    CHECK(narrow(widen(bn)) == bn);
    CHECK(widen(bn).size() == 9);
}

TEST_CASE("extension_of") {
    CHECK(extension_of(L"C:\\a\\b.MKV") == L"mkv");
    CHECK(extension_of(L"C:\\a.b\\file") == L"");
    CHECK(extension_of(L"noext") == L"");
}

TEST_CASE("natural ordering") {
    CHECK(natural_less(L"ep2.mp4", L"ep10.mp4"));
    CHECK_FALSE(natural_less(L"ep10.mp4", L"ep2.mp4"));
    CHECK(natural_less(L"A.mp4", L"b.mp4"));
}

TEST_CASE("long_path prefixes only when needed") {
    CHECK(paths::long_path(L"C:\\short.mp4") == L"C:\\short.mp4");
    std::wstring longp = L"C:\\" + std::wstring(300, L'x') + L".mp4";
    CHECK(paths::long_path(longp).starts_with(L"\\\\?\\C:\\"));
    std::wstring unc = L"\\\\server\\share\\" + std::wstring(300, L'y');
    CHECK(paths::long_path(unc).starts_with(L"\\\\?\\UNC\\server"));
}
