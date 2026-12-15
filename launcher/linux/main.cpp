// cs-demo-ui on Linux: plays a CS2 demo with the HUD, then takes the HUD out of the game. docs/linux.md.

#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "demo_kind.h"
#include "game.h"
#include "history_cache.h"
#include "hud_contract.h"
#include "hud_history_file.h"
#include "hud_shot_index.h"
#include "player.h"
#include "status.h"
#include "summary.h"
#include "win_files.h"

namespace fs = std::filesystem;

namespace {

volatile sig_atomic_t g_isStopRequested = 0;

constexpr size_t kHistoryFilesKept = 5;
constexpr int kNoRepairCode = 3;
constexpr const char* kCheckedCs2Version = "1.42.0.1";  // launcher/src/main.cpp's

void SayLine(const std::string& text) {
    printf("%s\n", text.c_str());
    fflush(stdout);
}

constexpr char kUsage[] =
    "cs-demo-ui: plays a CS2 demo with the HUD, then removes the HUD from the game.\n"
    "\n"
    "  cs-demo-ui <demo.dem> [options] [-- <CS2 launch options>]\n"
    "  cs-demo-ui --restore      Only remove the HUD an earlier session left in the game.\n"
    "  cs-demo-ui --settings     Print where the panel's settings are.\n"
    "\n"
    "  --game <folder>           CS2's folder, the one that holds game/cs2.sh. Default: the one Steam installed.\n"
    "  --player <who>            Who the camera follows: auto (your Steam account, the default), off or a SteamID64.\n"
    "  --pause                   Wait for Enter before closing, for a terminal that closes with the program.\n"
    "\n"
    "Without a demo, a file dialog opens (kdialog or zenity). \"game\", \"player\" and \"recordings\" can also be set\n"
    "in ~/.config/cs-demo-ui/cs-demo-ui.ini, one \"name = value\" per line.";

struct Options {
    enum class Mode { Play, Restore, Settings, Help } mode = Mode::Play;
    std::string demo;
    std::string game;
    std::string player;
    bool hasPlayer = false;
    bool pause = false;
    std::vector<std::string> extra;
    std::string error;
};

Options ParseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; i++) {
        std::string argument = argv[i];
        if (argument == "--") {
            options.extra.assign(argv + i + 1, argv + argc);
            break;
        }
        if (argument == "--help" || argument == "-h") {
            options.mode = Options::Mode::Help;
        } else if (argument == "--restore") {
            options.mode = Options::Mode::Restore;
        } else if (argument == "--settings") {
            options.mode = Options::Mode::Settings;
        } else if (argument == "--pause") {
            options.pause = true;
        } else if ((argument == "--game" || argument == "--player") && i + 1 < argc) {
            options.hasPlayer = options.hasPlayer || argument == "--player";
            (argument == "--game" ? options.game : options.player) = argv[++i];
        } else if (argument.size() > 1 && argument[0] == '-') {
            options.error = "unknown or incomplete option " + argument;
            return options;
        } else if (options.demo.empty()) {
            options.demo = argument;
        } else {
            options.error = "more than one demo given";
            return options;
        }
    }
    return options;
}

std::string Env(const char* name) {
    const char* value = getenv(name);
    return value != nullptr ? value : "";
}

std::string FolderOfThisProgram() {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
    return length > 0 && length < (ssize_t)sizeof(path) ? fs::path(std::string(path, (size_t)length)).parent_path()
                                                        : fs::path(".");
}

struct Spawn {
    std::vector<std::string> arguments;
    std::vector<std::string> environment;  // NAME=value, added to ours
    std::string output;                    // "" : ours
    int niceness = 0;
    bool ownGroup = false;
};

pid_t Start(const Spawn& spawn) {
    std::vector<char*> argv;
    for (const std::string& argument : spawn.arguments) {
        argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);
    fflush(stdout);
    pid_t child = fork();
    if (child != 0) {
        return child;
    }
    if (spawn.ownGroup) {
        setpgid(0, 0);
    }
    for (const std::string& variable : spawn.environment) {
        putenv(const_cast<char*>(variable.c_str()));
    }
    if (spawn.niceness != 0) {
        setpriority(PRIO_PROCESS, 0, spawn.niceness);
    }
    if (!spawn.output.empty()) {
        int input = open("/dev/null", O_RDONLY);
        int output = open(spawn.output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (input >= 0 && output >= 0) {
            dup2(input, 0);
            dup2(output, 1);
            dup2(output, 2);
        }
    }
    execvp(argv[0], argv.data());
    _exit(127);
}

// -1 while it runs.
int ExitCodeOf(pid_t child, bool wait) {
    int status = 0;
    pid_t result;
    do {
        result = waitpid(child, &status, wait ? 0 : WNOHANG);
    } while (result < 0 && errno == EINTR && !(wait && g_isStopRequested));
    if (result == 0 || (result < 0 && errno == EINTR)) {
        return -1;
    }
    return result == child && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

std::string OutputOf(const std::string& command) {
    std::string text;
    FILE* pipe = popen(command.c_str(), "r");
    if (pipe == nullptr) {
        return "";
    }
    char buffer[4096];
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
        text.append(buffer, read);
    }
    pclose(pipe);
    while (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    return text;
}

std::string PickDemo() {
    if (Env("DISPLAY").empty() && Env("WAYLAND_DISPLAY").empty()) {
        return "";
    }
    return OutputOf(
        "if command -v kdialog >/dev/null; then kdialog --title cs-demo-ui --getopenfilename \"$HOME\" "
        "'CS2 demos (*.dem)' 2>/dev/null; elif command -v zenity >/dev/null; then zenity --file-selection "
        "--title=cs-demo-ui --file-filter='*.dem' 2>/dev/null; fi");
}

struct Folders {
    std::string data;        // ~/.local/share/cs-demo-ui
    std::string recordings;
};

uint64_t WriteTimeOf(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0
               ? (uint64_t)info.st_mtim.tv_sec * 10000000u + (uint64_t)info.st_mtim.tv_nsec / 100u
               : 0;
}

uint64_t SizeOf(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 ? (uint64_t)info.st_size : 0;
}

struct History {
    std::string file;
    pid_t reader = 0;
};

History StartHistory(const std::string& demo, const std::string& reader, const std::string& data) {
    History history;
    if (!IsFile(reader)) {
        SayLine("hud-history isn't built: no steps or summary, and the graph starts empty after a seek.");
        return history;
    }
    std::string cache = data + "/history";
    std::string error;
    if (!CreateFolderTree(Widen(cache), &error)) {
        SayLine("Couldn't read the whole demo: " + error);
        return history;
    }
    // A rebuilt reader writes its own files.
    std::string readerId = std::to_string(SizeOf(reader)) + "-" + std::to_string(WriteTimeOf(reader));
    std::wstring name = HistoryFileName(Widen(demo), SizeOf(demo), WriteTimeOf(demo), readerId);
    std::vector<HistoryCacheEntry> entries;
    std::error_code ignored;
    for (const fs::directory_entry& entry : fs::directory_iterator(cache, ignored)) {
        entries.push_back({Widen(entry.path().filename().string()), WriteTimeOf(entry.path().string())});
    }
    uint64_t now = (uint64_t)time(nullptr) * 10000000u;
    for (const std::wstring& old : HistoryFilesToRemove(entries, kHistoryFilesKept, name, now)) {
        unlink((cache + "/" + Narrow(old)).c_str());
    }
    history.file = cache + "/" + Narrow(name);
    if (IsFile(history.file)) {
        SayLine("The whole demo was read before: after a seek, the graph shows the seconds before it.");
        return history;
    }
    Spawn spawn;
    spawn.arguments = {reader, "-demo", demo, "-out", history.file};
    spawn.output = data + "/history.log";
    spawn.niceness = 10;
    spawn.ownGroup = true;
    history.reader = Start(spawn);
    if (history.reader < 0) {
        history = History();
    }
    return history;
}

void PollHistory(History* history) {
    if (history->reader <= 0) {
        return;
    }
    int code = ExitCodeOf(history->reader, false);
    if (code < 0) {
        return;
    }
    history->reader = 0;
    SayLine(code == 0 && IsFile(history->file)
                ? "The whole demo is read: after a seek, the graph shows the seconds before it."
                : "Couldn't read the whole demo. No steps or summary this time, and the graph starts empty after a "
                  "seek.");
}

void StopHistory(History* history) {
    if (history->reader <= 0) {
        return;
    }
    kill(history->reader, SIGKILL);
    waitpid(history->reader, nullptr, 0);
    history->reader = 0;
    unlink((history->file + Narrow(kHistoryPartialSuffix)).c_str());
}

// What CS2 plays: the demo, a copy repaired by hud-history when CS2 would crash on it (validation.md, finding 57), or a
// link with a plain name, as CS2 can't open a path with other characters.
struct Playable {
    std::string path;
    bool isOurs = false;
    ~Playable() {
        if (isOurs) {
            unlink(path.c_str());
        }
    }
};

bool IsPlain(const std::string& path) { return IsBasicLatin(Widen(path)); }

bool MakePlayable(const std::string& demo, const std::string& reader, const std::string& data, Playable* playable,
                  std::string* error) {
    std::string folder = data + "/playable";
    if (!CreateFolderTree(Widen(folder), error)) {
        return false;
    }
    std::error_code ignored;
    for (const fs::directory_entry& entry : fs::directory_iterator(folder, ignored)) {
        if (entry.path().string() != demo) {
            unlink(entry.path().c_str());
        }
    }
    std::string name;
    for (char c : fs::path(demo).filename().string()) {
        name += (unsigned char)c > 0x7f || (unsigned char)c < 0x20 ? '_' : c;
    }
    std::string copy = folder + "/" + name;
    playable->path = demo;
    if (copy == demo) {
        return true;
    }
    if (IsFile(reader)) {
        Spawn spawn;
        spawn.arguments = {reader, "-demo", demo, "-repair-to", copy};
        spawn.output = data + "/repair.log";
        spawn.ownGroup = true;
        pid_t child = Start(spawn);
        int code = child > 0 ? ExitCodeOf(child, true) : 1;
        if (code < 0) {
            kill(child, SIGKILL);
            waitpid(child, nullptr, 0);
            unlink((copy + ".partial").c_str());
            return true;
        }
        if (code == 0 && IsFile(copy)) {
            SayLine("This demo would crash CS2 (a fault in some recordings, FACEIT's among them), so CS2 plays a fixed "
                    "copy. It's deleted when CS2 closes.");
            playable->path = copy;
            playable->isOurs = true;
        } else if (code != kNoRepairCode) {
            SayLine("Couldn't check whether this demo crashes CS2, see " + spawn.output + ".");
        }
    }
    if (!playable->isOurs && !IsPlain(demo)) {
        if (symlink(demo.c_str(), copy.c_str()) != 0) {
            *error = "CS2 can't play demos from a path with accents, and a link to it can't be made: " +
                     std::string(strerror(errno));
            return false;
        }
        playable->path = copy;
        playable->isOurs = true;
    }
    if (!IsPlain(playable->path)) {
        *error = "CS2 can't play demos from a path with accents: " + playable->path;
        return false;
    }
    return true;
}

std::string RecordingsFolder(const std::string& configured, const std::string& home) {
    if (!configured.empty()) {
        return Narrow(FullPath(Widen(configured)));
    }
    std::string videos = OutputOf("xdg-user-dir VIDEOS 2>/dev/null");
    return (videos.empty() || videos == home ? home + "/Videos" : videos) + "/cs-demo-ui";
}

int Restore(const LinuxGame& game, const std::string& recordings) {
    std::string error;
    if (!RemoveLinuxSession(game, recordings, SayLine, &error)) {
        SayLine("The HUD couldn't be removed: " + error + "\nClose CS2, then run: cs-demo-ui --restore");
        return 2;
    }
    SayLine("CS2 is back to normal.");
    return 0;
}

class LogTail {
   public:
    explicit LogTail(const std::string& path) : path_(path) {}

    void Poll() {
        FILE* file = fopen(path_.c_str(), "rb");
        if (file == nullptr) {
            return;
        }
        fseeko(file, 0, SEEK_END);
        if (ftello(file) < offset_) {
            offset_ = 0;
        }
        fseeko(file, offset_, SEEK_SET);
        char buffer[65536];
        size_t read;
        while ((read = fread(buffer, 1, sizeof(buffer), file)) > 0) {
            offset_ += (off_t)read;
            std::string text(buffer, read);
            for (const EventLine& line : watch_.Feed(text)) {
                SayLine(line.text);
            }
            NoteOverlay(text);
        }
        fclose(file);
    }

   private:
    // The panel can't draw without the layer, and only the log says so.
    void NoteOverlay(const std::string& text) {
        recent_ = (recent_ + text);
        if (!hasSaidNoLayer_ && (recent_.find("the Vulkan layer isn't loaded in the game") != std::string::npos ||
                                 recent_.find("the Vulkan layer is from another build") != std::string::npos)) {
            hasSaidNoLayer_ = true;
            SayLine("The HUD runs but CS2 didn't load its Vulkan layer, so no panel shows. docs/linux.md says what to "
                    "send.");
        }
        recent_.erase(0, recent_.size() > 256 ? recent_.size() - 256 : 0);
    }

    std::string path_;
    off_t offset_ = 0;
    HudLogWatch watch_;
    std::string recent_;
    bool hasSaidNoLayer_ = false;
};

// As launcher/src/main.cpp's SaySummary.
void SaySummary(const std::string& historyFile, const FollowChoice& follow, const std::string& demo,
                const std::string& data) {
    uint64_t steamId = follow.steamId;
    if (steamId == 0 || historyFile.empty() || !IsFile(historyFile)) {
        return;
    }
    HudHistoryFile file;
    std::string error;
    if (!file.Open(historyFile.c_str(), &error)) {
        return;
    }
    int row = file.FindPlayer(steamId, 0);
    std::vector<HudIndexedBurst> bursts;
    bool hasReliableSpeeds = false;
    if (row < 0 || !HudIndexBursts(file, row, &bursts, &hasReliableSpeeds)) {
        return;
    }
    if (!hasReliableSpeeds) {
        SayLine("Score unavailable. This demo lacks reliable movement data.");
        return;
    }
    std::string name = follow.isYou ? "" : file.PlayerName(row).empty() ? "player " + std::to_string(steamId)
                                                                        : file.PlayerName(row);
    DemoSummary summary = SummarizeBursts(bursts, file.TickInterval());
    std::vector<std::string> lines = FormatSummary(summary, name);
    if (lines.empty()) {
        SayLine("No first shots to judge in this demo.");
        return;
    }
    SayLine("");
    for (const std::string& line : lines) {
        SayLine(line);
    }
    std::string practise = PractiseLine(summary, name);
    if (!practise.empty()) {
        SayLine("  " + practise);
    }

    std::string progress = data + "/progress.csv";
    std::string demoName = fs::path(demo).filename().string();
    std::string text, ignored;
    if (IsFile(progress) && !ReadFile(progress, &text, &error)) {
        SayLine("  Not added to " + progress + ": " + error);
        return;
    }
    std::string pooled = PooledLine(PoolProgress(text, steamId, demoName, kPooledDemos), name);
    if (!pooled.empty()) {
        SayLine("  " + pooled);
    }
    char today[16];
    time_t now = time(nullptr);
    strftime(today, sizeof(today), "%Y-%m-%d", localtime(&now));
    text = ProgressCsvWith(text, ProgressCsvRow(today, demoName, file.MapName(), steamId, summary), steamId, demoName);
    if (!WriteFileAtomic(Widen(progress), Widen(progress + ".tmp"), text, &error)) {
        SayLine("  Couldn't add it to " + progress + ": " + error);
    }
}

void EndGame(const LinuxGame& game, pid_t child) {
    if (child > 0) {
        kill(-child, SIGTERM);
    }
    for (int i = 0; i < 100; i++) {
        bool isChildGone = child <= 0 || ExitCodeOf(child, false) >= 0;
        child = isChildGone ? 0 : child;
        std::vector<int> running = RunningCs2(game);
        if (isChildGone && running.empty()) {
            return;
        }
        for (int pid : running) {
            kill(pid, i < 80 ? SIGTERM : SIGKILL);
        }
        usleep(100 * 1000);
    }
}

// The Steam container shows the game only some folders: the home folder and the game's. The rest is asked for.
std::string SharedFolders(const std::string& home, const std::vector<std::string>& paths) {
    std::string shared = Env("PRESSURE_VESSEL_FILESYSTEMS_RW");
    for (const std::string& path : paths) {
        if (path.rfind(home + "/", 0) != 0 && path.find(':') == std::string::npos) {
            shared += (shared.empty() ? "" : ":") + path;
        }
    }
    return shared;
}

int Play(const Options& options, const LauncherConfig& config, const LinuxGame& game,
         const std::vector<std::string>& steams, const Folders& folders, const std::string& home) {
    FollowSetting setting;
    std::string error;
    if (!ParseFollow(options.hasPlayer ? options.player : config.player, &setting, &error)) {
        SayLine("Error: the player " + error + ".");
        return 1;
    }
    std::string demo = options.demo.empty() ? PickDemo() : options.demo;
    if (demo.empty()) {
        SayLine(kUsage);
        return 1;
    }
    std::error_code code;
    fs::path real = fs::canonical(demo, code);
    if (code || !IsFile(real.string())) {
        SayLine("Error: demo not found: " + demo);
        return 1;
    }
    demo = real.string();
    FILE* file = fopen(demo.c_str(), "rb");
    std::string header(kDemoHeaderBytes, '\0');
    header.resize(file != nullptr ? fread(header.data(), 1, header.size(), file) : 0);
    if (file != nullptr) {
        fclose(file);
    }
    DemoGame kind = DemoGameOf(header);
    if (kind != DemoGame::Cs2) {
        SayLine(kind == DemoGame::Csgo ? "Error: this is a CS:GO demo. On Linux only CS2 demos play with the HUD."
                                       : "Error: not a CS2 demo: " + demo);
        return 1;
    }
    if (!IsSteamRunning()) {
        SayLine("Error: Steam isn't running. Start Steam first.");
        return 1;
    }
    std::string runtime;
    if (!FindSteamApp(steams, "1628350", "SteamLinuxRuntime_sniper", "_v2-entry-point", &runtime)) {
        std::string beside = fs::path(game.root).parent_path().string() + "/SteamLinuxRuntime_sniper";
        if (!IsFile(beside + "/_v2-entry-point")) {
            SayLine("Error: Steam Linux Runtime 3.0 (sniper) isn't installed. Start CS2 from Steam once: Steam "
                    "installs it.");
            return 1;
        }
        runtime = beside;
    }

    std::string steamInf, ignored;
    if (ReadFile(game.steamInf, &steamInf, &ignored)) {
        std::string line = Cs2VersionLine(Cs2PatchVersion(steamInf), kCheckedCs2Version);
        if (!line.empty()) {
            SayLine(line);
        }
    }
    FollowChoice follow =
        ChooseFollowPlayer(setting, options.hasPlayer ? "--player" : "cs-demo-ui.ini", SignedInAccount(steams));
    if (follow.steamId != 0) {
        SayLine("The camera follows " + follow.how + " when " + (follow.isYou ? "you're" : "they're") +
                " in the demo.");
    }

    std::string program = FolderOfThisProgram();
    std::string reader = program + "/hud-history";
    Playable playable;
    if (!MakePlayable(demo, reader, folders.data, &playable, &error)) {
        SayLine("Error: " + error);
        return 1;
    }
    if (g_isStopRequested) {
        return 1;
    }

    char id[48];
    time_t now = time(nullptr);
    size_t length = strftime(id, sizeof(id), "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(id + length, sizeof(id) - length, "-%d", (int)getpid());
    if (!InstallLinuxSession(game, program, id, &error)) {
        SayLine("Error: " + error);
        return std::max(Restore(game, folders.recordings), 1);
    }
    unlink(game.log.c_str());
    unlink(game.layerLog.c_str());

    History history = StartHistory(demo, reader, folders.data);

    Spawn spawn;
    spawn.arguments = {runtime + "/_v2-entry-point", "--verb=waitforexitandrun", "--", game.script, "-insecure",
                       "-novid"};
    std::vector<std::wstring> extra;
    for (const std::string& argument : options.extra) {
        extra.push_back(Widen(argument));
    }
    if (!history.file.empty() && !SetsConvar(extra, kDemoPredict)) {
        spawn.arguments.insert(spawn.arguments.end(), {Narrow(kDemoPredict), "2"});
    }
    spawn.arguments.insert(spawn.arguments.end(), {"+playdemo", playable.path});
    spawn.arguments.insert(spawn.arguments.end(), options.extra.begin(), options.extra.end());
    spawn.environment = LayerEnvironment(game);
    spawn.environment.push_back(std::string(kHudEnvFollowPlayer) + "=" +
                                (follow.steamId != 0 ? std::to_string(follow.steamId) : ""));
    spawn.environment.push_back(std::string(kHudEnvHistoryFile) + "=" + history.file);
    std::string shared = SharedFolders(home, {fs::path(demo).parent_path().string(), game.root, folders.data});
    if (!shared.empty()) {
        spawn.environment.push_back("PRESSURE_VESSEL_FILESYSTEMS_RW=" + shared);
    }
    // Which layers the loader found, for game.log.
    if (Env("VK_LOADER_DEBUG").empty()) {
        spawn.environment.push_back("VK_LOADER_DEBUG=layer,error");
    }
    spawn.output = folders.data + "/game.log";
    spawn.ownGroup = true;

    SayLine("Starting CS2 with the HUD. Ctrl+C here closes it.");
    pid_t child = g_isStopRequested ? -1 : Start(spawn);
    LogTail tail(game.log);
    int gameCode = -1;
    while (child > 0 && !g_isStopRequested) {
        usleep(500 * 1000);
        tail.Poll();
        PollHistory(&history);
        if (gameCode < 0) {
            gameCode = ExitCodeOf(child, false);
        }
        if (gameCode >= 0 && RunningCs2(game).empty()) {
            break;
        }
    }
    if (g_isStopRequested) {
        SayLine("Closing CS2.");
        EndGame(game, gameCode < 0 ? child : 0);
    }
    tail.Poll();
    bool hasPlayed = IsFile(game.log);
    StopHistory(&history);
    int result = Restore(game, folders.recordings);
    if (!hasPlayed && !g_isStopRequested) {
        SayLine("CS2 closed before the HUD was loaded (code " + std::to_string(gameCode) + "). What it printed: " +
                spawn.output);
        return std::max(result, 1);
    }
    SaySummary(history.file, follow, demo, folders.data);
    return result;
}

int Run(const Options& options) {
    if (options.mode == Options::Mode::Help) {
        SayLine(kUsage);
        return 0;
    }
    if (!options.error.empty()) {
        SayLine("Error: " + options.error + ". cs-demo-ui --help lists the options.");
        return 1;
    }
    if (geteuid() == 0) {
        SayLine("Error: don't run cs-demo-ui as root.");
        return 1;
    }
    std::string home = Env("HOME");
    Folders folders;
    folders.data = Narrow(HudDataFolder());
    std::string error;
    if (home.empty() || !CreateFolderTree(Widen(folders.data), &error)) {
        SayLine("Error: " + (error.empty() ? std::string("HOME isn't set") : error));
        return 1;
    }
    std::string configText, ignored;
    std::string configFolder = Env("XDG_CONFIG_HOME").empty() ? home + "/.config" : Env("XDG_CONFIG_HOME");
    ReadFile(configFolder + "/cs-demo-ui/cs-demo-ui.ini", &configText, &ignored);
    LauncherConfig config = ParseLauncherConfig(configText);
    folders.recordings = RecordingsFolder(config.recordings, home);

    std::vector<std::string> steams = SteamFolders(home);
    std::string root = !options.game.empty() ? options.game : config.game;
    if (root.empty() &&
        !FindSteamApp(steams, "730", "Counter-Strike Global Offensive", "game/cs2.sh", &root)) {
        SayLine("Error: CS2 isn't installed in any Steam library. Use --game <CS2 folder>.");
        return 1;
    }
    LinuxGame game = MakeLinuxGame(root);
    if (!IsFile(game.script)) {
        SayLine("Error: no game/cs2.sh in " + game.root);
        return 1;
    }
    if (options.mode == Options::Mode::Settings) {
        SayLine(game.settings + (IsFile(game.settings) ? "" : " (written once CS2 plays a demo with the HUD)") +
                "\nEdit it only while CS2 is closed. Deleting it puts every setting back to its default.");
        return 0;
    }

    // Released by the kernel when this process ends, however it ends.
    int lock = open((folders.data + "/session.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) != 0) {
        SayLine("Error: cs-demo-ui is already running.");
        return 1;
    }
    if (!RunningCs2(game).empty()) {
        SayLine("Error: CS2 is already open. Close it first: cs-demo-ui has to start it.");
        return 1;
    }
    bool hasLeftovers = HasSession(game);
    if (options.mode == Options::Mode::Restore) {
        if (!hasLeftovers) {
            SayLine("Nothing to remove: the HUD isn't in CS2.");
            return 0;
        }
        return Restore(game, folders.recordings);
    }
    if (hasLeftovers) {
        SayLine("Removing the HUD an earlier session left in CS2.");
        int result = Restore(game, folders.recordings);
        if (result != 0) {
            return result;
        }
    }
    return Play(options, config, game, steams, folders, home);
}

}  // namespace

int main(int argc, char** argv) {
    struct sigaction action = {};
    action.sa_handler = [](int) { g_isStopRequested = 1; };
    for (int signalNumber : {SIGINT, SIGTERM, SIGHUP}) {
        sigaction(signalNumber, &action, nullptr);
    }
    signal(SIGPIPE, SIG_IGN);

    Options options = ParseOptions(argc, argv);
    int result = Run(options);
    if (options.pause && !g_isStopRequested && isatty(0)) {
        printf("\nPress Enter to close.");
        fflush(stdout);
        getchar();
    }
    return result;
}
