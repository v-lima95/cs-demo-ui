// cs-demo-ui on Linux: plays a CS2 demo with the HUD, then takes the HUD out of the game. docs/linux.md.

#include <fcntl.h>
#include <pthread.h>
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
#include <thread>
#include <vector>

#include "command_line.h"
#include "config.h"
#include "demo_kind.h"
#include "events.h"
#include "game.h"
#include "history_cache.h"
#include "hud_contract.h"
#include "hud_history_file.h"
#include "hud_shot_index.h"
#include "match_stats.h"
#include "player.h"
#include "status.h"
#include "summary.h"
#include "win_files.h"

namespace fs = std::filesystem;

namespace {

volatile sig_atomic_t g_isStopRequested = 0;
// --events: for cs-demo-ui-window, each line tagged with its kind (events.h), and "stop" on stdin.
bool g_isEvents = false;
pthread_t g_mainThread;

constexpr size_t kHistoryFilesKept = 5;
constexpr int kNoRepairCode = 3;
constexpr const char* kCheckedCs2Version = "1.42.0.1";  // launcher/src/main.cpp's

void SayAs(const char* kind, const std::string& text) {
    if (g_isEvents) {
        printf("%s", EventLines(kind, text).c_str());
    } else {
        printf("%s\n", text.c_str());
    }
    fflush(stdout);
}

void SayLine(const std::string& text) { SayAs(kEventStep, text); }

void SayError(const std::string& text) { SayAs(kEventRefused, "Error: " + text); }

// Where the two launchers do the same, the lines are the Windows one's (launcher/src/main.cpp), so the window reads
// alike on both.
constexpr const char* kNoWholeDemo = "No steps or summary this time, and the graph starts empty after a seek.";

std::string StartingLine(const std::vector<std::string>& extra) {
    std::string line = "Starting CS2";
    for (size_t i = 0; i < extra.size(); i++) {
        line += (i == 0 ? " with " : " ") + extra[i];
    }
    return line + ".";
}

// Commands from cs-demo-ui-window. A closed stdin changes nothing: the session still ends when CS2 closes.
void ReadCommands() {
    std::string line;
    char c = 0;
    while (read(0, &c, 1) == 1) {
        if (c != '\n') {
            line += c;
            continue;
        }
        if (line == kCommandStop) {
            // Wakes the main thread from its wait, as Ctrl+C does.
            pthread_kill(g_mainThread, SIGINT);
        }
        line.clear();
    }
}

constexpr char kUsage[] =
    "cs-demo-ui: plays a CS2 demo with the HUD, then removes the HUD from the game.\n"
    "\n"
    "  cs-demo-ui <demo.dem> [options] [-- <CS2 launch options>]\n"
    "  cs-demo-ui --restore      Only remove the HUD an earlier session left in the game.\n"
    "  cs-demo-ui --settings     Print where the panel's settings are.\n"
    "  cs-demo-ui --preview <demo.dem>  Read the demo and list its map and players, without starting CS2.\n"
    "\n"
    "  --game <folder>           CS2's folder, the one that holds game/cs2.sh. Default: the one Steam installed.\n"
    "  --player <who>            Who the camera follows: auto (your Steam account, the default), off or a SteamID64.\n"
    "  --pause                   Wait for Enter before closing, for a terminal that closes with the program.\n"
    "  --wait                    Wait for Steam to start or CS2 to close instead of refusing.\n"
    "  --events                  For cs-demo-ui-window: each line tagged with its kind; stdin takes stop.\n"
    "\n"
    "Without a demo, a file dialog opens (kdialog or zenity). \"game\", \"player\" and \"recordings\" can also be set\n"
    "in ~/.config/cs-demo-ui/cs-demo-ui.ini, one \"name = value\" per line.";

struct Options {
    enum class Mode { Play, Restore, Settings, Preview, Help } mode = Mode::Play;
    std::string demo;
    std::string game;
    std::string player;
    bool hasPlayer = false;
    bool pause = false;
    bool wait = false;
    bool events = false;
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
        } else if (argument == "--preview") {
            options.mode = Options::Mode::Preview;
        } else if (argument == "--pause") {
            options.pause = true;
        } else if (argument == "--wait") {
            options.wait = true;
        } else if (argument == "--events") {
            options.events = true;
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
    std::string data;  // ~/.local/share/cs-demo-ui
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
    time_t started = 0;
};

History StartHistory(const std::string& demo, const std::string& reader, const std::string& data) {
    History history;
    if (!IsFile(reader)) {
        SayAs(kEventHistoryOff, std::string("hud-history is missing next to cs-demo-ui. ") + kNoWholeDemo);
        return history;
    }
    std::string cache = data + "/history";
    std::string error;
    if (!CreateFolderTree(Widen(cache), &error)) {
        SayAs(kEventHistoryOff, "Couldn't read the whole demo (" + error + "). " + kNoWholeDemo);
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
        SayAs(kEventHistoryReady,
              "The whole demo was read before: after a seek, the graph shows the seconds before it.");
        return history;
    }
    Spawn spawn;
    spawn.arguments = {reader, "-demo", demo, "-out", history.file};
    spawn.output = data + "/history.log";
    spawn.niceness = 10;
    spawn.ownGroup = true;
    history.reader = Start(spawn);
    if (history.reader < 0) {
        SayAs(kEventHistoryOff, std::string("Couldn't read the whole demo (hud-history can't start). ") + kNoWholeDemo);
        return History();
    }
    history.started = time(nullptr);
    SayAs(kEventHistoryReading, "Reading the whole demo while CS2 starts.");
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
    if (code == 0 && IsFile(history->file)) {
        long long seconds = (long long)(time(nullptr) - history->started);
        SayAs(kEventHistoryReady, "Read the whole demo in " + std::to_string(seconds) +
                                      " s: after a seek, the graph shows the seconds before it.");
    } else {
        SayAs(kEventHistoryOff, std::string("Couldn't read the whole demo. ") + kNoWholeDemo);
    }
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
        if (child < 0) {
            SayAs(kEventWarning, std::string("Couldn't check whether this demo crashes CS2: ") + strerror(errno));
        }
        int code = child > 0 ? ExitCodeOf(child, true) : kNoRepairCode;
        if (code < 0) {
            kill(child, SIGKILL);
            waitpid(child, nullptr, 0);
            unlink((copy + ".partial").c_str());
            return true;
        }
        if (code == 0 && IsFile(copy)) {
            SayAs(kEventWarning,
                  "This demo would crash CS2 (a fault in some recordings, FACEIT's among them), so CS2 plays a fixed "
                  "copy. It's deleted when CS2 closes.");
            playable->path = copy;
            playable->isOurs = true;
        } else if (code != kNoRepairCode) {
            SayAs(kEventWarning, "CS2 may crash right after loading this demo: a fixed copy couldn't be made.");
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
    Say saved = [](const std::string& text) { SayAs(kEventRecordings, text); };
    if (!RemoveLinuxSession(game, recordings, saved, &error)) {
        SayAs(kEventNotClean, "The HUD couldn't be removed: " + error);
        if (!g_isEvents) {
            SayLine("Close CS2, then run: cs-demo-ui --restore");
        }
        return 2;
    }
    SayAs(kEventClean, "CS2 is back to normal.");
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
                SayAs(line.kind.c_str(), line.text);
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
            SayAs(kEventWarning,
                  "The HUD runs but CS2 didn't load its Vulkan layer, so no panel shows. docs/linux.md says what to "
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
    if (steamId == 0 || historyFile.empty()) {
        return;
    }
    std::string name = follow.isYou ? "" : "player " + std::to_string(steamId);
    HudHistoryFile file;
    std::string error;
    if (!IsFile(historyFile) || !file.Open(historyFile.c_str(), &error)) {
        SayLine("No summary of " + SummaryOwner(name) + " shots: the whole demo wasn't read.");
        return;
    }
    int row = file.FindPlayer(steamId, 0);
    if (row < 0) {
        return;
    }
    if (!follow.isYou && !file.PlayerName(row).empty()) {
        name = file.PlayerName(row);
    }
    std::vector<HudIndexedBurst> bursts;
    bool hasReliableSpeeds = false;
    if (!HudIndexBursts(file, row, &bursts, &hasReliableSpeeds)) {
        SayLine("No summary of " + SummaryOwner(name) + " shots: the whole demo wasn't read.");
        return;
    }
    MatchStats stats = SummarizeMatch(file, row, bursts);
    if (g_isEvents) {
        for (const std::string& line : MatchStatLines(stats)) {
            SayAs(kEventStat, line);
        }
    } else {
        SayLine("Match: " + std::to_string(stats.kills) + " kills, " + std::to_string(stats.deaths) + " deaths, " +
                std::to_string(stats.assists) + " assists, " + std::to_string(stats.headshots) + " headshots, " +
                std::to_string(stats.shots) + " shots.");
    }
    if (!hasReliableSpeeds) {
        SayLine("Score unavailable. This demo lacks reliable movement data.");
        return;
    }
    DemoSummary summary = SummarizeBursts(bursts, file.TickInterval());
    if (summary.firstShots > 0 && summary.JudgedShots() == 0) {
        SayLine("Score unavailable. No first shots could be judged.");
        return;
    }
    std::vector<std::string> lines = FormatSummary(summary, name);
    if (lines.empty()) {
        SayLine(follow.isYou ? std::string("No first shots of yours in this demo's match.")
                             : "No first shots of " + name + " in this demo's match.");
        return;
    }
    SayLine("");
    for (const std::string& line : lines) {
        SayAs(kEventSummary, line);
    }
    std::string practise = PractiseLine(summary, name);
    if (!practise.empty()) {
        SayAs(kEventPractise, "  " + practise);
    }
    if (g_isEvents) {
        SayAs(kEventBreakdown, SummaryBreakdown(summary));
    }

    std::string progress = data + "/progress.csv";
    std::string demoName = fs::path(demo).filename().string();
    std::string text;
    if (IsFile(progress) && !ReadFile(progress, &text, &error)) {
        SayLine("  Not added to " + progress + ": " + error);
        if (g_isEvents) {
            SayAs(kEventScore, ScoreText(summary, PooledProgress(), name));
        }
        return;
    }
    PooledProgress pooled = PoolProgress(text, steamId, demoName, kPooledDemos);
    std::string pooledLine = PooledLine(pooled, name);
    if (!pooledLine.empty()) {
        SayAs(kEventPooled, "  " + pooledLine);
    }
    if (g_isEvents) {
        SayAs(kEventScore, ScoreText(summary, pooled, name));
    }
    char today[16];
    time_t now = time(nullptr);
    strftime(today, sizeof(today), "%Y-%m-%d", localtime(&now));
    text = ProgressCsvWith(text, ProgressCsvRow(today, demoName, file.MapName(), steamId, summary, &stats), steamId,
                           demoName);
    if (WriteFileAtomic(Widen(progress), Widen(progress + ".tmp"), text, &error)) {
        SayLine("  Added to " + progress + ".");
    } else {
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

// With --wait, as the Windows launcher's WaitWhileBlocked: false when stopped meanwhile.
template <typename IsBlocked>
bool WaitWhile(const IsBlocked& isBlocked, const std::string& reason) {
    SayAs(kEventWait, reason);
    while (!g_isStopRequested && isBlocked()) {
        usleep(500 * 1000);
    }
    if (g_isStopRequested) {
        SayLine("Stopped before CS2 started.");
        return false;
    }
    return true;
}

int Play(const Options& options, const LauncherConfig& config, const LinuxGame& game,
         const std::vector<std::string>& steams, const Folders& folders, const std::string& home) {
    FollowSetting setting;
    std::string error;
    if (!ParseFollow(options.hasPlayer ? options.player : config.player, &setting, &error)) {
        SayError("the player " + error + ".");
        return 1;
    }
    std::string demo = options.demo.empty() ? PickDemo() : options.demo;
    if (demo.empty()) {
        if (g_isEvents) {
            SayError("no demo given.");
        } else {
            SayLine(kUsage);
        }
        return 1;
    }
    std::error_code code;
    fs::path real = fs::canonical(demo, code);
    if (code || !IsFile(real.string())) {
        SayError("demo not found: " + demo);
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
        SayError(kind == DemoGame::Csgo ? "this is a CS:GO demo. On Linux only CS2 demos play with the HUD."
                                        : "not a CS2 demo: " + demo);
        return 1;
    }
    if (!IsSteamRunning()) {
        if (!options.wait) {
            SayAs(kEventRefused, "Not starting: Steam isn't running. Start Steam first.");
            return 1;
        }
        if (!WaitWhile([] { return !IsSteamRunning(); }, "Steam isn't running. Start Steam first.")) {
            return 1;
        }
    }
    std::string runtime;
    if (!FindSteamApp(steams, "1628350", "SteamLinuxRuntime_sniper", "_v2-entry-point", &runtime)) {
        std::string beside = fs::path(game.root).parent_path().string() + "/SteamLinuxRuntime_sniper";
        if (!IsFile(beside + "/_v2-entry-point")) {
            SayError("Steam Linux Runtime 3.0 (sniper) isn't installed. Start CS2 from Steam once: Steam installs it.");
            return 1;
        }
        runtime = beside;
    }

    std::string steamInf, ignored;
    if (ReadFile(game.steamInf, &steamInf, &ignored)) {
        std::string version = Cs2PatchVersion(steamInf);
        std::string line = Cs2VersionLine(version, kCheckedCs2Version);
        if (!line.empty()) {
            SayAs(CompareVersions(version, kCheckedCs2Version) > 0 ? kEventWarning : kEventStep, line);
        }
    }
    FollowChoice follow =
        ChooseFollowPlayer(setting, options.hasPlayer ? "--player" : "cs-demo-ui.ini", SignedInAccount(steams));
    if (follow.steamId != 0 && !g_isEvents) {
        SayLine("The camera follows " + follow.how + " when " + (follow.isYou ? "you're" : "they're") +
                " in the demo.");
    }

    std::string program = FolderOfThisProgram();
    std::string reader = program + "/hud-history";
    Playable playable;
    if (!MakePlayable(demo, reader, folders.data, &playable, &error)) {
        SayError(error);
        return 1;
    }
    if (g_isStopRequested) {
        SayLine("Stopped before CS2 started.");
        return 1;
    }

    char id[48];
    time_t now = time(nullptr);
    size_t length = strftime(id, sizeof(id), "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(id + length, sizeof(id) - length, "-%d", (int)getpid());
    if (!InstallLinuxSession(game, program, id, &error)) {
        SayError(error);
        return std::max(Restore(game, folders.recordings), 1);
    }
    SayAs(kEventInstalled, "Added the HUD until the game closes.");
    unlink(game.log.c_str());
    unlink(game.layerLog.c_str());

    History history = StartHistory(demo, reader, folders.data);

    Spawn spawn;
    spawn.arguments = {
        runtime + "/_v2-entry-point", "--verb=waitforexitandrun", "--", game.script, "-insecure", "-novid"};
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

    SayLine(StartingLine(options.extra));
    pid_t child = g_isStopRequested ? -1 : Start(spawn);
    if (child > 0) {
        SayAs(kEventRunning, std::string("CS2 is running.") + (g_isEvents ? "" : " Ctrl+C here closes it."));
    }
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
    SayAs(kEventClosed, g_isStopRequested ? "Removing the HUD." : "CS2 closed. Removing the HUD.");
    int result = Restore(game, folders.recordings);
    if (!hasPlayed && !g_isStopRequested) {
        SayError("CS2 closed before the HUD was loaded (code " + std::to_string(gameCode) +
                 "). What it printed: " + spawn.output);
        return std::max(result, 1);
    }
    SaySummary(history.file, follow, demo, folders.data);
    return result;
}

// --preview: reads the whole demo as a session would, so the session after it finds the file made, then lists the
// match's players for the window to pick one.
int Preview(const Options& options, const Folders& folders, const std::vector<std::string>& steams) {
    std::error_code code;
    fs::path real = fs::canonical(options.demo, code);
    if (options.demo.empty() || code || !IsFile(real.string())) {
        SayError("demo not found: " + options.demo);
        return 1;
    }
    std::string demo = real.string();
    FILE* file = fopen(demo.c_str(), "rb");
    std::string header(kDemoHeaderBytes, '\0');
    header.resize(file != nullptr ? fread(header.data(), 1, header.size(), file) : 0);
    if (file != nullptr) {
        fclose(file);
    }
    if (DemoGameOf(header) != DemoGame::Cs2) {
        SayError("not a CS2 demo: " + demo);
        return 1;
    }
    uint32_t account = SignedInAccount(steams);
    if (account != 0) {
        SayAs(kEventPreviewYou, std::to_string(kSteamId64Base + account));
    }
    History history = StartHistory(demo, FolderOfThisProgram() + "/hud-history", folders.data);
    while (history.reader > 0 && !g_isStopRequested) {
        usleep(200 * 1000);
        PollHistory(&history);
    }
    if (g_isStopRequested) {
        StopHistory(&history);
        return 1;
    }
    HudHistoryFile read;
    std::string error;
    if (history.file.empty() || !IsFile(history.file) || !read.Open(history.file.c_str(), &error)) {
        SayError("the demo's players couldn't be read" + (error.empty() ? std::string() : ": " + error));
        return 1;
    }
    for (const PreviewPlayer& player : PreviewPlayers(read)) {
        SayAs(kEventPreviewPlayer, PreviewPlayerLine(player));
    }
    SayAs(kEventPreviewReady, read.MapName());
    return 0;
}

int Run(const Options& options) {
    if (options.mode == Options::Mode::Help) {
        SayLine(kUsage);
        return 0;
    }
    if (!options.error.empty()) {
        SayError(options.error + ". cs-demo-ui --help lists the options.");
        return 1;
    }
    if (geteuid() == 0) {
        SayError("don't run cs-demo-ui as root.");
        return 1;
    }
    std::string home = Env("HOME");
    Folders folders;
    folders.data = Narrow(HudDataFolder());
    std::string error;
    if (home.empty() || !CreateFolderTree(Widen(folders.data), &error)) {
        SayError(error.empty() ? std::string("HOME isn't set") : error);
        return 1;
    }
    std::string configText, ignored;
    std::string configFolder = Env("XDG_CONFIG_HOME").empty() ? home + "/.config" : Env("XDG_CONFIG_HOME");
    ReadFile(configFolder + "/cs-demo-ui/cs-demo-ui.ini", &configText, &ignored);
    LauncherConfig config = ParseLauncherConfig(configText);
    folders.recordings = RecordingsFolder(config.recordings, home);

    std::vector<std::string> steams = SteamFolders(home);
    if (options.mode == Options::Mode::Preview) {
        return Preview(options, folders, steams);
    }
    std::string root = !options.game.empty() ? options.game : config.game;
    if (root.empty() && !FindSteamApp(steams, "730", "Counter-Strike Global Offensive", "game/cs2.sh", &root)) {
        // Without CS2 there's no HUD to take out of it: linux/install.sh --uninstall relies on that.
        if (options.mode == Options::Mode::Restore) {
            SayAs(kEventClean, "Nothing to remove: CS2 isn't installed in any Steam library.");
            return 0;
        }
        SayError("CS2 isn't installed in any Steam library. Use --game <CS2 folder>.");
        return 1;
    }
    LinuxGame game = MakeLinuxGame(root);
    if (!IsFile(game.script)) {
        SayError("no game/cs2.sh in " + game.root);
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
        SayError("cs-demo-ui is already playing a demo. Close that game first.");
        return 1;
    }
    if (!RunningCs2(game).empty()) {
        const char* busy = "CS2 is already open. Close it first.";
        if (!options.wait || options.mode != Options::Mode::Play) {
            SayError(busy);
            return 1;
        }
        if (!WaitWhile([&] { return !RunningCs2(game).empty(); }, busy)) {
            return 1;
        }
    }
    bool hasLeftovers = HasSession(game);
    if (options.mode == Options::Mode::Restore) {
        if (!hasLeftovers) {
            SayAs(kEventClean, "Nothing to remove: the HUD isn't in CS2.");
            return 0;
        }
        return Restore(game, folders.recordings);
    }
    if (hasLeftovers) {
        SayLine("Removing the HUD an earlier session left in " + game.root + ".");
        Say saved = [](const std::string& text) { SayAs(kEventRecordings, text); };
        if (!RemoveLinuxSession(game, folders.recordings, saved, &error)) {
            SayAs(kEventNotClean, "Couldn't remove it: " + error);
            if (!g_isEvents) {
                SayLine("Fix the problem above, then run: cs-demo-ui --restore");
            }
            return 2;
        }
        SayLine("Removed.");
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
    g_isEvents = options.events;
    g_mainThread = pthread_self();
    if (g_isEvents) {
        std::thread(ReadCommands).detach();
    }
    int result = Run(options);
    if (options.pause && !g_isStopRequested && isatty(0)) {
        printf("\nPress Enter to close.");
        fflush(stdout);
        getchar();
    }
    return result;
}
