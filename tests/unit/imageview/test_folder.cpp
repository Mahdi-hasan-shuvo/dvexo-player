#include "image_writer.h"
#include "imageview/folder_navigator.h"

#include <doctest/doctest.h>
#include <fstream>
#include <set>

using namespace dvexo;
using namespace dvexo::imageview;

namespace {
void touch(const std::filesystem::path& p) {
    std::ofstream(p, std::ios::binary) << "x";
}
std::wstring name(const std::optional<std::filesystem::path>& p) {
    return p ? p->filename().wstring() : L"<none>";
}
} // namespace

TEST_CASE("natural order with Bangla names, filter, wraparound") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"folder_nav");
    const std::wstring chobi = L"\u099B\u09AC\u09BF"; // ছবি
    for (const std::wstring& n :
         {chobi + L" 10.png", chobi + L" 2.png", chobi + L" 1.png", std::wstring(L"Zeta.jpg"),
          std::wstring(L"alpha.PNG"), std::wstring(L"img10.jpg"), std::wstring(L"img9.jpg"),
          std::wstring(L"notes.txt")})
        touch(dir / n);
    std::filesystem::create_directory(dir / L"sub.png"); // directories are skipped

    FolderNavigator nav;
    REQUIRE(nav.open(dir / L"img9.jpg").ok());
    REQUIRE(nav.count() == 7); // txt and directory excluded
    std::vector<std::wstring> order;
    for (const auto& f : nav.files())
        order.push_back(f.filename().wstring());
    auto pos = [&](const std::wstring& n) {
        return std::find(order.begin(), order.end(), n) - order.begin();
    };
    CHECK(pos(L"alpha.PNG") < pos(L"img9.jpg"));
    CHECK(pos(L"img9.jpg") < pos(L"img10.jpg"));
    CHECK(pos(L"img10.jpg") < pos(L"Zeta.jpg"));
    CHECK(pos(chobi + L" 1.png") < pos(chobi + L" 2.png"));
    CHECK(pos(chobi + L" 2.png") < pos(chobi + L" 10.png"));

    CHECK(nav.current().filename() == L"img9.jpg");
    CHECK(name(nav.next()) == L"img10.jpg");
    CHECK(name(nav.previous()) == L"img9.jpg");
    // Wraparound both ways.
    nav.go_to(nav.count() - 1);
    const std::wstring first = order.front();
    CHECK(name(nav.next()) == first);
    CHECK(name(nav.previous()) == order.back());
}

TEST_CASE("deleted files are skipped and removed") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"folder_del");
    for (const wchar_t* n : {L"1.png", L"2.png", L"3.png", L"4.png"})
        touch(dir / n);
    FolderNavigator nav;
    REQUIRE(nav.open(dir / L"1.png").ok());
    std::filesystem::remove(dir / L"2.png");
    CHECK(name(nav.next()) == L"3.png"); // 2 vanished on disk
    CHECK(nav.count() == 3);

    // Current file deleted by the app (Recycle Bin), then next/previous.
    std::filesystem::remove(dir / L"3.png");
    nav.remove(dir / L"3.png");
    CHECK(nav.current().empty());
    CHECK(name(nav.next()) == L"4.png");
    nav.remove(dir / L"4.png");
    std::filesystem::remove(dir / L"4.png");
    CHECK(name(nav.previous()) == L"1.png");
    std::filesystem::remove(dir / L"1.png");
    CHECK_FALSE(nav.next().has_value());
    CHECK(nav.empty());
}

TEST_CASE("opened file is kept even if the filter rejects it; refresh picks up new files") {
    test::ComInit com;
    auto dir = test::fresh_dir(L"folder_refresh");
    touch(dir / L"a.png");
    touch(dir / L"odd.xyz");
    FolderNavigator nav;
    REQUIRE(nav.open(dir / L"odd.xyz").ok());
    CHECK(nav.count() == 2);
    CHECK(nav.current().filename() == L"odd.xyz");
    touch(dir / L"b.png");
    REQUIRE(nav.refresh().ok());
    CHECK(nav.count() == 3); // b.png added, the opened odd.xyz kept
    CHECK(nav.current().filename() == L"odd.xyz");
    std::filesystem::remove(dir / L"odd.xyz");
    REQUIRE(nav.refresh().ok());
    CHECK(nav.count() == 2);
    CHECK(nav.current().empty());
    CHECK(name(nav.next()) == L"a.png");

    FolderNavigator custom;
    REQUIRE(
        custom.open(dir / L"a.png", [](const std::filesystem::path& p) { return p.extension() == L".png"; })
            .ok());
    CHECK(custom.count() == 2);
}

TEST_CASE("missing folder does not crash") {
    FolderNavigator nav;
    auto st = nav.open(L"Z:\\definitely\\not\\here\\x.png");
    CHECK_FALSE(st.ok());
    CHECK(nav.count() == 1);
}
