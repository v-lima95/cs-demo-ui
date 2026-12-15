// The Linux launcher's side of the game's folder, shared/posix_files.cpp and the plugin's memory probe.

#include <doctest/doctest.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "game.h"
#include "gameinfo_session.h"
#include "hud_memory_probe.h"
#include "win_files.h"

namespace fs = std::filesystem;

namespace {

constexpr char kGameinfo[] =
    "\"GameInfo\"\r\n{\r\n\tFileSystem\r\n\t{\r\n\t\tSearchPaths\r\n\t\t{\r\n\t\t\tGame_LowViolence\tcsgo_lv\r\n"
    "\t\t\tGame\tcsgo\r\n\t\t\tGame\tcsgo_imported\r\n\t\t}\r\n\t}\r\n}\r\n";

void Write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string Read(const fs::path& path) {
    std::string text, error;
    return ReadFile(path.string(), &text, &error) ? text : "<" + error + ">";
}

struct Sandbox {
    fs::path root;
    Sandbox() {
        char name[] = "/tmp/cs-demo-ui-test-XXXXXX";
        root = mkdtemp(name);
        Write(root / "files/libserver.so", "plugin");
        Write(root / "files/libcs_demo_ui_vulkan_layer.so", "layer");
        Write(root / "files/cs_demo_ui_layer.json.in", "{\"library_path\": \"@LIBRARY@\"}");
        Write(root / "cs2/game/csgo/gameinfo.gi", kGameinfo);
        Write(root / "cs2/game/cs2.sh", "");
    }
    ~Sandbox() { fs::remove_all(root); }
    LinuxGame Game() const { return MakeLinuxGame((root / "cs2").string()); }
    std::string Files() const { return (root / "files").string(); }
    std::string Movies() const { return (root / "videos").string(); }
};

void Quiet(const std::string&) {}

}  // namespace

TEST_CASE("linux: a session goes in and comes out without a trace") {
    Sandbox box;
    LinuxGame game = box.Game();
    std::string error;
    chmod(game.gameinfo.c_str(), 0664);
    CHECK_FALSE(HasSession(game));
    REQUIRE(InstallLinuxSession(game, box.Files(), "20261215-1", &error));
    CHECK(HasSession(game));
    CHECK(HasSessionLine(Read(game.gameinfo)));
    CHECK(Read(game.pluginFolder + "/bin/linuxsteamrt64/libserver.so") == "plugin");
    std::string layer = game.pluginFolder + "/vulkan/libcs_demo_ui_vulkan_layer.so";
    CHECK(Read(layer) == "layer");
    CHECK(Read(game.manifestFolder + "/cs_demo_ui_overlay.json") == "{\"library_path\": \"" + layer + "\"}");

    REQUIRE(RemoveLinuxSession(game, box.Movies(), Quiet, &error));
    CHECK_FALSE(HasSession(game));
    CHECK(Read(game.gameinfo) == kGameinfo);
    CHECK_FALSE(fs::exists(game.pluginFolder));
    struct stat info;
    REQUIRE(stat(game.gameinfo.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0664);
}

TEST_CASE("linux: only the session's line goes when Steam changed gameinfo.gi meanwhile") {
    Sandbox box;
    LinuxGame game = box.Game();
    std::string error;
    REQUIRE(InstallLinuxSession(game, box.Files(), "1", &error));
    Write(game.gameinfo, Read(game.gameinfo) + "// updated\r\n");
    REQUIRE(RemoveLinuxSession(game, box.Movies(), Quiet, &error));
    CHECK(Read(game.gameinfo) == std::string(kGameinfo) + "// updated\r\n");
}

TEST_CASE("linux: CS Demo Manager's plugin, a second session and missing files are refused") {
    Sandbox box;
    LinuxGame game = box.Game();
    std::string error;
    std::string csdm = kGameinfo;
    csdm.insert(csdm.find("\t\t\tGame\tcsgo\r"), "\t\t\tGame\tcsgo/csdm\r\n");
    Write(game.gameinfo, csdm);
    CHECK_FALSE(InstallLinuxSession(game, box.Files(), "1", &error));
    CHECK(Read(game.gameinfo) == csdm);
    CHECK_FALSE(fs::exists(game.pluginFolder));

    Write(game.gameinfo, kGameinfo);
    REQUIRE(InstallLinuxSession(game, box.Files(), "1", &error));
    CHECK_FALSE(InstallLinuxSession(game, box.Files(), "2", &error));
    REQUIRE(RemoveLinuxSession(game, box.Movies(), Quiet, &error));
    fs::remove(box.root / "files/libserver.so");
    CHECK_FALSE(InstallLinuxSession(game, box.Files(), "3", &error));
    CHECK(Read(game.gameinfo) == kGameinfo);
}

TEST_CASE("linux: recordings are kept, links aren't followed") {
    Sandbox box;
    LinuxGame game = box.Game();
    std::string error;
    Write(box.root / "precious/file", "mine");
    REQUIRE(InstallLinuxSession(game, box.Files(), "1", &error));
    fs::create_directory_symlink(box.root / "precious", game.pluginFolder + "/link");
    Write(game.pluginFolder + "/movie/clip.mp4", "new");
    Write(box.Movies() + "/clip.mp4", "old");
    REQUIRE(RemoveLinuxSession(game, box.Movies(), Quiet, &error));
    CHECK(Read(box.Movies() + "/clip.mp4") == "old");
    CHECK(Read(box.Movies() + "/clip (2).mp4") == "new");
    CHECK(Read(box.root / "precious/file") == "mine");
}

TEST_CASE("linux: CS2 in a second Steam library, and the account signed in last") {
    Sandbox box;
    fs::path steam = box.root / "home/.local/share/Steam";
    fs::path library = box.root / "disk/Jogos";
    Write(steam / "steamapps/libraryfolders.vdf", "\"libraryfolders\"\n{\n\"0\"\n{\n\"path\" \"" + steam.string() +
                                                      "\"\n\"apps\" { \"228980\" \"1\" }\n}\n\"1\"\n{\n\"path\" \"" +
                                                      library.string() + "\"\n\"apps\" { \"730\" \"1\" }\n}\n}\n");
    Write(library / "steamapps/common/Counter-Strike Global Offensive/game/cs2.sh", "");
    Write(steam / "config/loginusers.vdf",
          "\"users\"\n{\n\"76561197960265729\" { \"MostRecent\" \"0\" }\n"
          "\"76561197960265772\" { \"MostRecent\" \"1\" }\n}\n");
    fs::create_directories(box.root / "home/.steam");
    fs::create_directory_symlink(steam, box.root / "home/.steam/steam");

    std::vector<std::string> steams = SteamFolders((box.root / "home").string());
    REQUIRE(steams.size() == 1);
    std::string folder;
    REQUIRE(FindSteamApp(steams, "730", "Counter-Strike Global Offensive", "game/cs2.sh", &folder));
    CHECK(folder == (library / "steamapps/common/Counter-Strike Global Offensive").string());
    CHECK(SignedInAccount(steams) == 44);
}

TEST_CASE("posix_files: UTF-8 both ways, and full paths") {
    std::string text =
        "/home/jo\xC3\xA3o/V\xC3\xAD"
        "deos/\xE2\x96\xB6\xF0\x9F\x8E\xAE.dem";
    CHECK(Narrow(Widen(text)) == text);
    CHECK(Widen(text).size() == 24);
    CHECK(Narrow(Widen("a\xC3")).substr(0, 1) == "a");
    CHECK(Narrow(FullPath(L"/a/./b/../c//d/")) == "/a/c/d");
    CHECK(Narrow(FullPath(L"/../..")) == "/");
}

TEST_CASE("memory probe: unreadable pages are reported, not read") {
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    char* pages = (char*)mmap(nullptr, 40 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    REQUIRE(pages != MAP_FAILED);
    CHECK(HudProbeReadable(pages, 40 * page));
    mprotect(pages + 39 * page, page, PROT_NONE);
    HudTakeProbeFaultCount();
    CHECK(HudProbeReadable(pages + 39 * page - 8, 8));
    CHECK_FALSE(HudProbeReadable(pages + 39 * page - 4, 8));
    CHECK_FALSE(HudProbeReadable(pages, 40 * page));
    CHECK_FALSE(HudProbeReadable((void*)0x10000, 8));
    CHECK(HudTakeProbeFaultCount() == 3);
    munmap(pages, 40 * page);
}
