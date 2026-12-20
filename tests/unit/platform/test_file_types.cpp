#include "common/strings.h"
#include "platform/file_types.h"
#include "shellext/thumbhost_ids.h"

#include <doctest/doctest.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace dvexo;
using namespace dvexo::platform;

namespace {

// Parses installer/file_types.txt: "family: ext ext ...", '#' comments.
std::map<std::string, std::vector<std::string>> read_installer_list() {
    std::ifstream in(std::string(DVEXO_SOURCE_DIR) + "/installer/file_types.txt");
    REQUIRE(in.good());
    std::map<std::string, std::vector<std::string>> out;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const auto colon = line.find(':');
        REQUIRE(colon != std::string::npos);
        std::istringstream words(line.substr(colon + 1));
        std::string ext;
        auto& list = out[line.substr(0, colon)];
        while (words >> ext)
            list.push_back(ext);
    }
    return out;
}

} // namespace

TEST_CASE("file_types.h matches installer/file_types.txt exactly (same order)") {
    const auto installer = read_installer_list();
    CHECK(installer.size() == kAllFamilies.size() + 1); // + "thumbnails"
    for (MediaFamily f : kAllFamilies) {
        const std::string key = narrow(family_key(f));
        REQUIRE(installer.count(key) == 1);
        std::vector<std::string> cpp;
        for (auto e : extensions(f))
            cpp.push_back(narrow(e));
        CHECK_MESSAGE(cpp == installer.at(key), "family " << key);
    }
}

TEST_CASE("installer thumbnail list matches thumbhost.dll and is a subset of video") {
    const auto installer = read_installer_list();
    REQUIRE(installer.count("thumbnails") == 1);
    std::vector<std::string> shellext;
    for (const wchar_t* e : dvexo::shellext::kVideoExtensions)
        shellext.push_back(narrow(e));
    CHECK(installer.at("thumbnails") == shellext);
    for (const auto& e : shellext)
        CHECK_MESSAGE(family_of(widen(e)) == MediaFamily::Video, e);
}

TEST_CASE("extensions are lowercase, dotless and unique across families") {
    std::set<std::wstring> seen;
    for (MediaFamily f : kAllFamilies) {
        for (auto e : extensions(f)) {
            CHECK(!e.empty());
            for (wchar_t c : e)
                CHECK(((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')));
            CHECK_MESSAGE(seen.insert(std::wstring(e)).second, narrow(e));
        }
    }
}

TEST_CASE("family_of accepts bare extensions, dotted extensions and paths") {
    CHECK(family_of(L"mkv") == MediaFamily::Video);
    CHECK(family_of(L".MKV") == MediaFamily::Video);
    CHECK(family_of(L"C:\\Movies\\\u09ac\u09be\u0982\u09b2\u09be.Mp4") == MediaFamily::Video);
    CHECK(family_of(L"song.flac") == MediaFamily::Audio);
    CHECK(family_of(L"\\\\server\\share\\pic.HEIC") == MediaFamily::Image);
    CHECK_FALSE(family_of(L"readme.txt").has_value());
    CHECK_FALSE(family_of(L"C:\\folder.mkv\\noext").has_value());
    CHECK_FALSE(family_of(L"").has_value());
    CHECK(is_media_file(L"a.webm"));
}
