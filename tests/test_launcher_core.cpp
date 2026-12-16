#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "demo_kind.h"
#include "history_cache.h"
#include "vdf.h"

TEST_CASE("Steam libraries holding CS2, new and old libraryfolders.vdf") {
    const char* modern = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"228980"		"426716476"
		}
	}
	"1"
	{
		"path"		"D:\\SteamLibrary" // games drive
		"apps"
		{
			"730"		"64883410531"
		}
	}
})";
    VdfNode root;
    std::string error;
    REQUIRE(ParseVdf(modern, &root, &error));
    std::vector<std::string> libraries = FindSteamLibraries(root, "730");
    REQUIRE(libraries.size() == 1);
    CHECK(libraries[0] == "D:\\SteamLibrary");

    const char* old = "\"LibraryFolders\"\n{\n\t\"TimeNextStatsReport\"\t\"1\"\n\t\"1\"\t\"E:\\\\Games\"\n}\n";
    REQUIRE(ParseVdf(old, &root, &error));
    libraries = FindSteamLibraries(root, "730");
    REQUIRE(libraries.size() == 1);
    CHECK(libraries[0] == "E:\\Games");
}

TEST_CASE("appmanifest installdir and broken VDF") {
    VdfNode root;
    std::string error;
    REQUIRE(ParseVdf(
        "\"AppState\"\n{\n\t\"appid\"\t\t\"730\"\n\t\"installdir\"\t\t\"Counter-Strike Global Offensive\"\n}\n", &root,
        &error));
    const VdfNode* state = FindVdfChild(root, "appstate");
    REQUIRE(state != nullptr);
    const VdfNode* folder = FindVdfChild(*state, "InstallDir");
    REQUIRE(folder != nullptr);
    CHECK(folder->value == "Counter-Strike Global Offensive");

    CHECK_FALSE(ParseVdf("\"a\"\n{\n\"b\" \"c\"\n", &root, &error));
    CHECK_FALSE(ParseVdf("\"a\" \"unterminated", &root, &error));
    CHECK_FALSE(ParseVdf("}", &root, &error));
}

TEST_CASE("a TrueView setting of the player's own wins") {
    CHECK_FALSE(SetsConvar({L"+cl_demo_predict_x", L"1"}, kDemoPredict));
    CHECK(SetsConvar({L"-sw", L"+cl_demo_predict"}, kDemoPredict));
    CHECK(SetsConvar({L"+CL_Demo_Predict", L"0"}, kDemoPredict));
    CHECK(SetsConvar({L"+cl_demo_predict 1"}, kDemoPredict));
}

TEST_CASE("which game a demo is for") {
    std::string source1(kDemoHeaderBytes, '\0');
    source1.replace(0, 8, std::string("HL2DEMO\0", 8));
    source1.replace(kDemoGameFolderOffset, 4, "csgo");
    CHECK(DemoGameOf(source1) == DemoGame::Csgo);
    CHECK(DemoGameOf(source1.substr(0, kDemoHeaderBytes - 1)) == DemoGame::Unknown);
    source1.replace(kDemoGameFolderOffset, 5, "csgox");
    CHECK(DemoGameOf(source1) == DemoGame::OtherSource1);
    source1.replace(kDemoGameFolderOffset, 5, std::string("tf\0\0\0", 5));
    CHECK(DemoGameOf(source1) == DemoGame::OtherSource1);
    CHECK(DemoGameOf(std::string("PBDEMS2\0\x10\x20", 10)) == DemoGame::Cs2);
    CHECK(DemoGameOf("PBDEMS2") == DemoGame::Unknown);
    CHECK(DemoGameOf("") == DemoGame::Unknown);
    CHECK(DemoGameOf(std::string(2000, 'x')) == DemoGame::Unknown);
}

TEST_CASE("demo paths must be basic Latin") {
    CHECK(IsBasicLatin(L"C:\\demos\\navi-vs-falcons m1.dem"));
    CHECK_FALSE(IsBasicLatin(L"C:\\Users\\Zo\u00eb\\a.dem"));
    CHECK_FALSE(IsBasicLatin(L"C:\\\u0434\u0435\u043c\u043e\\a.dem"));
}

TEST_CASE("cs-demo-ui.ini") {
    LauncherConfig config = ParseLauncherConfig(
        "\xEF\xBB\xBF# comment\r\n; other comment\r\nGame = \"D:\\cs2 copy\"\r\nbroken line\r\nother = "
        "1\r\nPLAYER=off\r\n");
    CHECK(config.game == "D:\\cs2 copy");
    CHECK(config.player == "off");
    CHECK(config.recordings.empty());
    CHECK(ParseLauncherConfig("game=C:\\a\ngame = C:\\b\n").game == "C:\\b");
    CHECK(ParseLauncherConfig("recordings = D:\\clips").recordings == "D:\\clips");
    CHECK(ParseLauncherConfig("csgo = D:\\csgo legacy").csgo == "D:\\csgo legacy");
    CHECK(ParseLauncherConfig("csgo = D:\\csgo legacy").game.empty());
}

TEST_CASE("history cache: one file per demo version, the newest few kept") {
    const std::wstring demo = L"C:\\demos\\furia-vs-natus-vincere-m1-ancient.dem";
    const std::string reader = "2989ded44360a1f1108d529cb1ed5396f2942e51092227be776047985ea70103";
    std::wstring name = HistoryFileName(demo, 461318231, 1000, reader);
    CHECK(name.size() == std::wstring(L"furia-vs-natus-vincere-m1-ancient-").size() + 16 + 8);
    CHECK(name.rfind(L"furia-vs-natus-vincere-m1-ancient-", 0) == 0);
    CHECK(name.substr(name.size() - 8) == L".hudhist");
    CHECK(HistoryFileName(L"c:\\DEMOS\\furia-vs-natus-vincere-m1-ancient.dem", 461318231, 1000, reader) == name);
    std::string upperReader = reader;
    for (char& c : upperReader) {
        c = (char)toupper((unsigned char)c);
    }
    CHECK(HistoryFileName(demo, 461318231, 1000, upperReader) == name);
    CHECK(HistoryFileName(demo, 461318232, 1000, reader) != name);
    CHECK(HistoryFileName(demo, 461318231, 1001, reader) != name);
    CHECK(HistoryFileName(L"C:\\other\\furia-vs-natus-vincere-m1-ancient.dem", 461318231, 1000, reader) != name);
    CHECK(HistoryFileName(demo, 461318231, 1000, std::string(64, '0')) != name);
    CHECK(HistoryFileName(L"D:\\x\\my demo (1).DEM", 1, 1, reader).rfind(L"my_demo__1_-", 0) == 0);
    CHECK(HistoryFileName(L"match.dem", 1, 1, reader).rfind(L"match-", 0) == 0);

    const uint64_t hour = 36000000000ULL;
    std::vector<HistoryCacheEntry> entries = {
        {L"a-1.hudhist", 10 * hour},
        {L"b-2.hudhist", 20 * hour},
        {L"c-3.hudhist", 30 * hour},
        {L"d-4.hudhist", 40 * hour},
        {L"e-5.hudhist", 50 * hour},
        {L"f-6.hudhist", 60 * hour},
        {L"old.hudhist.partial", 59 * hour},
        {L"new.hudhist.partial", 61 * hour - 1},
        {L"notes.txt", 1},
    };
    std::vector<std::wstring> removed = HistoryFilesToRemove(entries, 3, L"a-1.hudhist", 61 * hour);
    std::vector<std::wstring> expected = {L"old.hudhist.partial", L"b-2.hudhist", L"c-3.hudhist", L"d-4.hudhist"};
    CHECK(removed == expected);
    CHECK(HistoryFilesToRemove({{L"a-1.hudhist", 1}}, 5, L"z.hudhist", 2).empty());
}