#pragma once

#include <functional>
#include <string>
#include <vector>

// Where things are on Linux, and the session in the game's folder: the counterpart of src/session.h. Paths are UTF-8.

struct LinuxGame {
    std::string root;
    std::string script;        // game/cs2.sh
    std::string gameinfo;      // game/csgo/gameinfo.gi
    std::string gameinfoTemp;  // Beside it, for the rename
    std::string steamInf;
    std::string settings;
    std::string log;
    std::string layerLog;
    std::string pluginFolder;  // game/csgo/cs_demo_ui: everything the launcher adds, besides one line in gameinfo.gi
    std::string layerFolder;
    std::string manifestFolder;
};

LinuxGame MakeLinuxGame(const std::string& root);

// The Steam folders that exist, the usual one first.
std::vector<std::string> SteamFolders(const std::string& home);
bool FindSteamApp(const std::vector<std::string>& steams, const std::string& appId, const std::string& defaultFolder,
                  const std::string& needed, std::string* folder);
// The 32-bit account of the Steam user signed in last, 0 when unknown.
unsigned SignedInAccount(const std::vector<std::string>& steams);

using Say = std::function<void(const std::string&)>;

bool HasSession(const LinuxGame& game);
// files: the folder with the plugin and the layer.
bool InstallLinuxSession(const LinuxGame& game, const std::string& files, const std::string& sessionId,
                         std::string* error);
// recordings: where startmovie's files go.
bool RemoveLinuxSession(const LinuxGame& game, const std::string& recordings, const Say& say, std::string* error);

// The variables that make the Vulkan loader find and enable the layer, as NAME=value.
std::vector<std::string> LayerEnvironment(const LinuxGame& game);

// The processes of this copy of CS2, dedicated servers left out.
std::vector<int> RunningCs2(const LinuxGame& game);
bool IsSteamRunning();

bool ReadFile(const std::string& path, std::string* bytes, std::string* error);
bool IsFile(const std::string& path);
bool IsFolder(const std::string& path);
