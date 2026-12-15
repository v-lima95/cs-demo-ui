#include "game.h"

#include <dirent.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "config.h"
#include "gameinfo_session.h"
#include "hud_contract.h"
#include "vdf.h"
#include "win_files.h"

namespace fs = std::filesystem;

static constexpr char kPluginFile[] = "libserver.so";
static constexpr char kLayerFile[] = "libcs_demo_ui_vulkan_layer.so";
static constexpr char kManifestFile[] = "cs_demo_ui_overlay.json";
static constexpr char kBinFolder[] = "linuxsteamrt64";

bool IsFile(const std::string& path) {
    std::error_code ignored;
    return fs::is_regular_file(path, ignored);
}

bool IsFolder(const std::string& path) {
    std::error_code ignored;
    return fs::is_directory(path, ignored);
}

bool ReadFile(const std::string& path, std::string* bytes, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file || IsFolder(path)) {
        *error = "can't read " + path;
        return false;
    }
    std::ostringstream content;
    content << file.rdbuf();
    *bytes = content.str();
    return true;
}

static bool WriteFile(const std::string& path, const std::string& temp, const std::string& bytes, std::string* error) {
    return WriteFileAtomic(Widen(path), Widen(temp), bytes, error);
}

LinuxGame MakeLinuxGame(const std::string& root) {
    LinuxGame game;
    game.root = Narrow(FullPath(Widen(root)));
    std::string csgo = game.root + "/game/csgo";
    std::string bin = game.root + "/game/bin/" + kBinFolder;
    game.script = game.root + "/game/cs2.sh";
    game.gameinfo = csgo + "/gameinfo.gi";
    game.gameinfoTemp = game.gameinfo + kGameinfoTempSuffix;
    game.steamInf = csgo + "/steam.inf";
    game.settings = csgo + "/cfg/" + kHudSettingsFile;
    game.log = bin + "/" + kHudLogFile;
    game.layerLog = bin + "/csdm-vulkan.log";
    game.pluginFolder = csgo + "/" + kSessionFolder;
    // As overlay_linux.cpp's VULKAN_LAYER_LIB_PATH.
    game.layerFolder = game.pluginFolder + "/vulkan";
    game.manifestFolder = game.layerFolder + "/implicit_layer.d";
    return game;
}

std::vector<std::string> SteamFolders(const std::string& home) {
    std::vector<std::string> found;
    std::vector<fs::path> seen;
    const char* places[] = {"/.steam/steam",
                            "/.local/share/Steam",
                            "/.steam/root",
                            "/.steam/debian-installation",
                            "/.var/app/com.valvesoftware.Steam/.local/share/Steam",
                            "/snap/steam/common/.local/share/Steam"};
    for (const char* place : places) {
        std::error_code error;
        fs::path real = fs::canonical(home + place, error);
        bool isKnown = false;
        for (const fs::path& path : seen) {
            isKnown = isKnown || path == real;
        }
        if (!error && !isKnown && IsFolder(real.string() + "/steamapps")) {
            seen.push_back(real);
            found.push_back(real.string());
        }
    }
    return found;
}

bool FindSteamApp(const std::vector<std::string>& steams, const std::string& appId, const std::string& defaultFolder,
                  const std::string& needed, std::string* folder) {
    for (const std::string& steam : steams) {
        std::vector<std::string> libraries;
        std::string text, ignored;
        VdfNode root;
        if (ReadFile(steam + "/steamapps/libraryfolders.vdf", &text, &ignored) && ParseVdf(text, &root, &ignored)) {
            libraries = FindSteamLibraries(root, appId);
        }
        libraries.push_back(steam);
        for (const std::string& library : libraries) {
            std::string name = defaultFolder;
            VdfNode manifest;
            if (ReadFile(library + "/steamapps/appmanifest_" + appId + ".acf", &text, &ignored) &&
                ParseVdf(text, &manifest, &ignored)) {
                const VdfNode* state = FindVdfChild(manifest, "AppState");
                const VdfNode* installed = state != nullptr ? FindVdfChild(*state, "installdir") : nullptr;
                if (installed != nullptr && !installed->isBlock && !installed->value.empty()) {
                    name = installed->value;
                }
            }
            std::string candidate = library + "/steamapps/common/" + name;
            if (IsFile(candidate + "/" + needed)) {
                *folder = candidate;
                return true;
            }
        }
    }
    return false;
}

unsigned SignedInAccount(const std::vector<std::string>& steams) {
    for (const std::string& steam : steams) {
        std::string text, ignored;
        VdfNode root;
        if (!ReadFile(steam + "/config/loginusers.vdf", &text, &ignored) || !ParseVdf(text, &root, &ignored)) {
            continue;
        }
        const VdfNode* users = FindVdfChild(root, "users");
        if (users == nullptr) {
            continue;
        }
        for (const VdfNode& user : users->children) {
            const VdfNode* recent = FindVdfChild(user, "MostRecent");
            uint64_t id = strtoull(user.key.c_str(), nullptr, 10);
            if (recent != nullptr && recent->value == "1" && id > kSteamId64Base && id - kSteamId64Base <= UINT32_MAX) {
                return (unsigned)(id - kSteamId64Base);
            }
        }
    }
    return 0;
}

bool HasSession(const LinuxGame& game) {
    std::string content, ignored;
    std::error_code error;
    return (ReadFile(game.gameinfo, &content, &ignored) && HasSessionLine(content)) ||
           fs::symlink_status(game.pluginFolder, error).type() != fs::file_type::not_found || IsFile(game.gameinfoTemp);
}

static std::string JsonEscape(const std::string& text) {
    std::string escaped;
    for (char c : text) {
        if (c == '"' || c == '\\') {
            escaped += '\\';
        }
        escaped += c;
    }
    return escaped;
}

bool InstallLinuxSession(const LinuxGame& game, const std::string& files, const std::string& sessionId,
                         std::string* error) {
    std::string plugin, layer, manifest, original, patched;
    if (!ReadFile(files + "/" + kPluginFile, &plugin, error) || !ReadFile(files + "/" + kLayerFile, &layer, error) ||
        !ReadFile(files + "/cs_demo_ui_layer.json.in", &manifest, error) ||
        !ReadFile(game.gameinfo, &original, error)) {
        return false;
    }
    if (HasCsdmLine(original)) {
        *error =
            "CS Demo Manager's plugin is still in CS2. Close CS2 from CS Demo Manager so it removes it, then try "
            "again.";
        return false;
    }
    if (!InsertSessionLine(original, sessionId, &patched, error)) {
        return false;
    }
    const std::string placeholder = "@LIBRARY@";
    size_t at = manifest.find(placeholder);
    if (at == std::string::npos) {
        *error = "cs_demo_ui_layer.json.in is damaged";
        return false;
    }
    std::string library = game.layerFolder + "/" + kLayerFile;
    manifest.replace(at, placeholder.size(), JsonEscape(library));

    std::string bin = game.pluginFolder + "/bin/" + kBinFolder;
    std::string manifestPath = game.manifestFolder + "/" + kManifestFile;
    std::string pluginPath = bin + "/" + kPluginFile;
    if (!CreateFolderTree(Widen(bin), error) || !CreateFolderTree(Widen(game.manifestFolder), error) ||
        !WriteFile(pluginPath, pluginPath + ".tmp", plugin, error) ||
        !WriteFile(library, library + ".tmp", layer, error) ||
        !WriteFile(manifestPath, manifestPath + ".tmp", manifest, error)) {
        return false;
    }

    // The line goes in last, and only into the file it was worked out from.
    std::string current;
    if (!ReadFile(game.gameinfo, &current, error)) {
        return false;
    }
    if (current != original) {
        *error = "CS2's files changed while the HUD was added. If Steam is updating CS2, try again once it's done.";
        return false;
    }
    return WriteFile(game.gameinfo, game.gameinfoTemp, patched, error);
}

static bool SaveRecordings(const LinuxGame& game, const std::string& recordings, const Say& say, std::string* error) {
    fs::path movies = game.pluginFolder + "/movie";
    std::error_code code;
    if (fs::symlink_status(movies, code).type() != fs::file_type::directory || fs::is_empty(movies, code)) {
        return true;
    }
    if (!CreateFolderTree(Widen(recordings), error)) {
        return false;
    }
    std::vector<fs::path> entries;
    for (const fs::directory_entry& entry : fs::directory_iterator(movies, code)) {
        entries.push_back(entry.path());
    }
    for (const fs::path& entry : entries) {
        fs::path target = fs::path(recordings) / entry.filename();
        for (int i = 2; fs::exists(target, code); i++) {
            target = fs::path(recordings) /
                     (entry.stem().string() + " (" + std::to_string(i) + ")" + entry.extension().string());
        }
        fs::rename(entry, target, code);
        if (code) {
            // Another disk.
            fs::copy(entry, target, fs::copy_options::recursive | fs::copy_options::copy_symlinks, code);
        }
        if (code) {
            *error = "can't save " + entry.string() + " to " + recordings + ": " + code.message();
            return false;
        }
    }
    say("Saved the startmovie recordings to " + recordings + ".");
    return true;
}

bool RemoveLinuxSession(const LinuxGame& game, const std::string& recordings, const Say& say, std::string* error) {
    std::string content, cleaned;
    if (!ReadFile(game.gameinfo, &content, error)) {
        return false;
    }
    if (RemoveSessionLines(content, &cleaned) > 0 && !WriteFile(game.gameinfo, game.gameinfoTemp, cleaned, error)) {
        return false;
    }
    unlink(game.gameinfoTemp.c_str());
    if (!SaveRecordings(game, recordings, say, error)) {
        return false;
    }
    std::error_code code;
    // Removes a link itself, never what it points to.
    fs::remove_all(game.pluginFolder, code);
    if (code) {
        *error = "can't remove " + game.pluginFolder + ": " + code.message();
        return false;
    }
    return true;
}

static std::string Prepend(const std::string& value, const char* name, const char* fallback) {
    const char* current = getenv(name);
    std::string rest = current != nullptr && current[0] != '\0' ? current : fallback;
    return std::string(name) + "=" + value + (rest.empty() ? "" : ":" + rest);
}

// An implicit layer, as CS Demo Manager found CS2 to crash with an explicit one (VK_INSTANCE_LAYERS).
// VK_ADD_IMPLICIT_LAYER_PATH needs a loader from 1.3.234; XDG_DATA_DIRS covers older ones, which look in its folders'
// vulkan/implicit_layer.d.
std::vector<std::string> LayerEnvironment(const LinuxGame& game) {
    return {Prepend(game.manifestFolder, "VK_ADD_IMPLICIT_LAYER_PATH", ""),
            Prepend(game.pluginFolder, "XDG_DATA_DIRS", "/usr/local/share:/usr/share"), "ENABLE_CS_DEMO_UI_OVERLAY=1"};
}

template <typename Visit>
static void EachProcess(const Visit& visit) {
    DIR* proc = opendir("/proc");
    if (proc == nullptr) {
        return;
    }
    while (dirent* entry = readdir(proc)) {
        if (std::isdigit((unsigned char)entry->d_name[0])) {
            visit(atoi(entry->d_name), std::string("/proc/") + entry->d_name);
        }
    }
    closedir(proc);
}

std::vector<int> RunningCs2(const LinuxGame& game) {
    std::vector<int> found;
    std::error_code code;
    std::string real = fs::weakly_canonical(game.root, code).string();
    EachProcess([&](int pid, const std::string& folder) {
        std::string commandLine, ignored;
        if (pid == getpid() || !ReadFile(folder + "/cmdline", &commandLine, &ignored)) {
            return;
        }
        std::vector<std::string> arguments;
        std::stringstream stream(commandLine);
        std::string argument;
        while (std::getline(stream, argument, '\0')) {
            arguments.push_back(argument);
        }
        const std::string exe = std::string("/bin/") + kBinFolder + "/cs2";
        if (arguments.empty() || arguments[0].size() < exe.size() ||
            arguments[0].compare(arguments[0].size() - exe.size(), exe.size(), exe) != 0) {
            return;
        }
        for (const std::string& a : arguments) {
            if (a == "-dedicated") {
                return;
            }
        }
        // cs2.sh may start it by a relative path; then it counts, whichever copy it is.
        if (arguments[0][0] == '/' && arguments[0].rfind(game.root + "/", 0) != 0 &&
            arguments[0].rfind(real + "/", 0) != 0) {
            return;
        }
        found.push_back(pid);
    });
    return found;
}

bool IsSteamRunning() {
    bool isRunning = false;
    EachProcess([&](int, const std::string& folder) {
        std::string name, ignored;
        isRunning = isRunning || (ReadFile(folder + "/comm", &name, &ignored) && name == "steam\n");
    });
    return isRunning;
}
