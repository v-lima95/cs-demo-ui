// cs-demo-ui-window: launcher/window's window on Linux, drawn with SDL3. It runs cs-demo-ui --events for each session
// and shows its lines (launcher/README.md, "The window").

#include <SDL3/SDL.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "config.h"
#include "demo_kind.h"
#include "events.h"
#include "game.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "recent.h"
#include "win_files.h"
#include "window_model.h"
#include "window_ui.h"

#ifndef HUD_VERSION
#define HUD_VERSION "dev"
#endif

namespace fs = std::filesystem;

namespace {

enum class Job { None, Preview, Session, Cleanup };

constexpr Uint64 kChecksMilliseconds = 2000;
constexpr char kRootNote[] = "cs-demo-ui runs as root: start it normally, or demos won't start.";

SDL_Window* g_window = nullptr;
SDL_Renderer* g_renderer = nullptr;
Uint32 g_wakeEvent = 0;
int g_framesLeft = 3;
// Frames drawn since the last input because the picture still changed (a popup sizes itself in its first frame).
int g_settleFrames = 0;
uint64_t g_lastDrawHash = 0;

// Filled by other threads: the launcher's lines, demos from a second start, the file dialog's choice.
std::mutex g_lock;
std::vector<std::string> g_lines;
bool g_hasOutputEnded = false;
std::vector<std::string> g_given;
std::vector<std::string> g_picked;
bool g_isDialogOpen = false;

Job g_job = Job::None;
pid_t g_child = -1;
int g_input = -1;
std::thread g_reader;

WindowUi g_ui;
SessionView g_session;
std::string g_demo;
// Who the last session followed, for Watch again: a SteamID64, "auto" or "off".
std::string g_follow = "auto";
std::vector<std::wstring> g_recent;
std::vector<std::string> g_recentShown;
std::string g_home;
std::string g_data;
std::string g_program;
LauncherConfig g_config;
bool g_hasGame = false;
LinuxGame g_game;
std::string g_dumpPath;
std::string g_picturePath;
std::vector<UiItem> g_drawn;
std::string g_lastDump;
unsigned g_frame = 0;

std::string Env(const char* name) {
    const char* value = getenv(name);
    return value != nullptr ? value : "";
}

void Wake() {
    SDL_Event event = {};
    event.type = g_wakeEvent;
    SDL_PushEvent(&event);
}

void Redraw() {
    g_framesLeft = 3;
    g_settleFrames = 0;
}

std::string FolderOfThisProgram() {
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
    return length > 0 && length < (ssize_t)sizeof(path) ? fs::path(std::string(path, (size_t)length)).parent_path()
                                                        : fs::path(".");
}

std::string AbsolutePath(const std::string& path) { return Narrow(FullPath(Widen(path))); }

std::string FileName(const std::string& path) { return fs::path(path).filename().string(); }

std::string ReadStart(const std::string& path, size_t bytes) {
    std::string start(bytes, '\0');
    FILE* file = fopen(path.c_str(), "rb");
    start.resize(file != nullptr ? fread(start.data(), 1, bytes, file) : 0);
    if (file != nullptr) {
        fclose(file);
    }
    return start;
}

void SaveText(const std::string& path, const std::string& text) {
    std::string error;
    if (CreateFolderTree(Widen(g_data), &error)) {
        WriteFileAtomic(Widen(path), Widen(path + ".tmp"), text, &error);
    }
}

// Starts a program and forgets it: the grandchild is reparented, so no zombie is left.
void StartDetached(const std::vector<std::string>& arguments) {
    // Built before fork: the child of a process with threads may only make async-signal-safe calls.
    std::vector<char*> argv;
    for (const std::string& argument : arguments) {
        argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);
    pid_t child = fork();
    if (child == 0) {
        if (fork() == 0) {
            setsid();
            int null = open("/dev/null", O_RDWR);
            if (null >= 0) {
                dup2(null, 0);
                dup2(null, 1);
                dup2(null, 2);
            }
            execvp(argv[0], argv.data());
        }
        _exit(0);
    }
    if (child > 0) {
        waitpid(child, nullptr, 0);
    }
}

void OpenPath(const std::string& path) { StartDetached({"xdg-open", path}); }

// The launcher's own folder for startmovie recordings (launcher/linux/main.cpp).
std::string RecordingsFolder() {
    if (!g_config.recordings.empty()) {
        return AbsolutePath(g_config.recordings);
    }
    std::string videos;
    FILE* pipe = popen("xdg-user-dir VIDEOS 2>/dev/null", "r");
    if (pipe != nullptr) {
        char buffer[PATH_MAX];
        size_t read = fread(buffer, 1, sizeof(buffer), pipe);
        videos.assign(buffer, read);
        pclose(pipe);
    }
    while (!videos.empty() && videos.back() == '\n') {
        videos.pop_back();
    }
    return (videos.empty() || videos == g_home ? g_home + "/Videos" : videos) + "/cs-demo-ui";
}

// --- The launcher as a child ---

bool IsChildRunning() { return g_child > 0; }

void ReadOutput(int pipe) {
    std::string partial;
    char buffer[4096];
    ssize_t read;
    while ((read = ::read(pipe, buffer, sizeof(buffer))) != 0) {
        if (read < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        partial.append(buffer, (size_t)read);
        {
            std::lock_guard<std::mutex> lock(g_lock);
            for (size_t newline = partial.find('\n'); newline != std::string::npos; newline = partial.find('\n')) {
                g_lines.push_back(partial.substr(0, newline));
                partial.erase(0, newline + 1);
            }
        }
        Wake();
    }
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (!partial.empty()) {
            g_lines.push_back(partial);
        }
        g_hasOutputEnded = true;
    }
    close(pipe);
    Wake();
}

std::vector<std::string> DevArguments() {
    std::vector<std::string> arguments;
    std::string text = Env("HUD_DEV_LAUNCHER_ARGS");
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(' ', start);
        end = end == std::string::npos ? text.size() : end;
        if (end > start) {
            arguments.push_back(text.substr(start, end - start));
        }
        start = end + 1;
    }
    return arguments;
}

bool StartChild(Job job, std::vector<std::string> arguments, std::string* error) {
    std::string launcher = g_program + "/cs-demo-ui";
    if (access(launcher.c_str(), X_OK) != 0) {
        *error = "cs-demo-ui is missing next to cs-demo-ui-window. Install cs-demo-ui again.";
        return false;
    }
    // The launcher's options come before "--", which only CS2's own may follow.
    std::vector<std::string> dev = DevArguments();
    auto split = std::find(dev.begin(), dev.end(), "--");
    arguments.insert(arguments.end(), dev.begin(), split);
    arguments.insert(arguments.begin(), launcher);
    arguments.insert(arguments.end(), split, dev.end());

    int output[2], input[2];
    if (pipe2(output, O_CLOEXEC) != 0) {
        *error = std::string("can't start cs-demo-ui: ") + strerror(errno);
        return false;
    }
    if (pipe2(input, O_CLOEXEC) != 0) {
        close(output[0]);
        close(output[1]);
        *error = std::string("can't start cs-demo-ui: ") + strerror(errno);
        return false;
    }
    std::vector<char*> argv;
    for (const std::string& argument : arguments) {
        argv.push_back(const_cast<char*>(argument.c_str()));
    }
    argv.push_back(nullptr);
    pid_t child = fork();
    if (child == 0) {
        dup2(input[0], 0);
        dup2(output[1], 1);
        dup2(output[1], 2);
        signal(SIGPIPE, SIG_DFL);
        execv(argv[0], argv.data());
        _exit(127);
    }
    int forkError = errno;
    close(output[1]);
    close(input[0]);
    if (child < 0) {
        close(output[0]);
        close(input[1]);
        *error = std::string("can't start cs-demo-ui: ") + strerror(forkError);
        return false;
    }
    g_child = child;
    g_input = input[1];
    g_job = job;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_lines.clear();
        g_hasOutputEnded = false;
    }
    g_reader = std::thread(ReadOutput, output[0]);
    return true;
}

void SendCommand(const char* command) {
    if (g_input < 0) {
        return;
    }
    std::string line = std::string(command) + "\n";
    ssize_t written = write(g_input, line.data(), line.size());
    (void)written;
}

void RefreshChecks() {
    WindowChecks checks;
    checks.isKnown = true;
    checks.isSteamRunning = IsSteamRunning();
    checks.isCs2Running = g_hasGame && !RunningCs2(g_game).empty();
    if (checks.isSteamRunning != g_ui.checks.isSteamRunning || checks.isCs2Running != g_ui.checks.isCs2Running ||
        !g_ui.checks.isKnown) {
        Redraw();
    }
    g_ui.checks = checks;
}

void Do(const UiResult& result);

// You when you played in the demo, else nobody picked: Play then follows nobody.
void ChooseDefaultPlayer() {
    g_ui.selected = 0;
    for (const PreviewPlayer& player : g_session.previewPlayers) {
        if (player.steamId != 0 && player.steamId == g_session.previewYou) {
            g_ui.selected = player.steamId;
        }
    }
}

void OnChildEnded() {
    int status = 0;
    int code = waitpid(g_child, &status, 0) == g_child && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    g_child = -1;
    if (g_input >= 0) {
        close(g_input);
        g_input = -1;
    }
    if (g_reader.joinable()) {
        g_reader.join();
    }
    Job job = g_job;
    g_job = Job::None;
    if (job == Job::Preview) {
        // The preview stays up: Play starts the session. Back left it already.
        g_session.Finish(code);
        if (g_ui.phase == WindowPhase::Preview) {
            ChooseDefaultPlayer();
            // For tests/linux/launcher_check.sh, which can't click: Play as soon as the players are known.
            if (!Env("HUD_DEV_WINDOW_AUTOPLAY").empty()) {
                UiResult play;
                play.action = UiAction::PreviewPlay;
                Do(play);
            }
        }
        RefreshChecks();
        return;
    }
    g_session.Finish(code);
    g_ui.phase = WindowPhase::Done;
    if ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS) == 0) {
        SDL_FlashWindow(g_window, SDL_FLASH_UNTIL_FOCUSED);
    }
    RefreshChecks();
}

void OnLines() {
    std::vector<std::string> lines;
    bool hasEnded = false;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        lines.swap(g_lines);
        hasEnded = g_hasOutputEnded;
        g_hasOutputEnded = false;
    }
    for (const std::string& line : lines) {
        g_session.Apply(ParseEventLine(line));
    }
    if (hasEnded && IsChildRunning()) {
        OnChildEnded();
    }
}

// --- Recent demos and the camera ---

std::string RecentPath() { return g_data + "/recent.txt"; }
std::string WindowIniPath() { return g_data + "/window.ini"; }

std::string DayOf(time_t time) {
    struct tm day = {}, today = {};
    time_t now = ::time(nullptr);
    if (localtime_r(&time, &day) == nullptr || localtime_r(&now, &today) == nullptr) {
        return "";
    }
    if (day.tm_year == today.tm_year && day.tm_yday == today.tm_yday) {
        return "today";
    }
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string text = std::to_string(day.tm_mday) + " " + kMonths[day.tm_mon];
    if (day.tm_year != today.tm_year) {
        text += " " + std::to_string(day.tm_year + 1900);
    }
    return text;
}

void RefreshRecent() {
    g_ui.recent.clear();
    g_recentShown.clear();
    for (const std::wstring& wide : g_recent) {
        std::string demo = Narrow(wide);
        struct stat info;
        if (stat(demo.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
            continue;
        }
        std::string map = MapDisplayName(DemoMapName(ReadStart(demo, kDemoMapBytes)));
        std::string day = DayOf(info.st_mtime);
        g_ui.recent.push_back({FileName(demo), map.empty() ? day : map + "  \xC2\xB7  " + day});
        g_recentShown.push_back(demo);
    }
}

void Remember(const std::string& demo) {
    AddRecent(&g_recent, Widen(demo));
    SaveText(RecentPath(), FormatRecent(g_recent));
    RefreshRecent();
}

// Text that isn't a setting, e.g. a SteamID64 half typed, stays as it is: the launcher refuses it and says why.
std::string FollowText() {
    FollowSetting follow = {g_ui.follow, 0};
    std::string error;
    if (g_ui.follow == FollowMode::Player && !ParseFollow(g_ui.player, &follow, &error)) {
        return g_ui.player;
    }
    return FormatFollow(follow);
}

void SaveFollow() { SaveText(WindowIniPath(), "player = " + FollowText() + "\n"); }

void LoadFollow() {
    std::string text, error;
    LauncherConfig config = g_config;
    if (ReadFile(WindowIniPath(), &text, &error)) {
        config = ParseLauncherConfig(text);
    }
    FollowSetting follow;
    bool isSetting = ParseFollow(config.player, &follow, &error);
    g_ui.follow = isSetting ? follow.mode : FollowMode::Player;
    if (g_ui.follow == FollowMode::Player) {
        snprintf(g_ui.player, sizeof(g_ui.player), "%s", (isSetting ? FormatFollow(follow) : config.player).c_str());
    }
}

// --- What the window does ---

// Reads the demo's players (cs-demo-ui --preview) and shows them; Play starts the session.
void StartPreview(const std::string& demo) {
    if (IsChildRunning()) {
        return;
    }
    g_demo = demo;
    Remember(demo);
    std::string start = ReadStart(demo, std::max(kDemoMapBytes, kDemoHeaderBytes));
    g_ui.game = "CS2";
    g_ui.mapName = MapDisplayName(DemoMapName(start));
    g_ui.demoName = FileName(demo);
    g_ui.isCleanup = false;
    g_ui.isDetailsOpen = false;
    g_ui.about.clear();
    g_ui.note.clear();
    g_ui.selected = 0;
    g_session = SessionView();
    g_ui.session = &g_session;
    g_ui.phase = WindowPhase::Preview;
    std::string error;
    if (!StartChild(Job::Preview, {"--events", "--preview", demo}, &error)) {
        g_session.Apply({kEventRefused, error});
        g_session.Finish(1);
    }
}

void StartSession(const std::string& demo, const std::string& follow) {
    if (IsChildRunning()) {
        return;
    }
    g_demo = demo;
    g_follow = follow;
    Remember(demo);
    std::string start = ReadStart(demo, std::max(kDemoMapBytes, kDemoHeaderBytes));
    g_ui.game = "CS2";
    g_ui.mapName = MapDisplayName(DemoMapName(start));
    g_ui.demoName = FileName(demo);
    g_ui.isCleanup = false;
    g_ui.isDetailsOpen = false;
    g_ui.about.clear();
    g_ui.note.clear();
    g_session = SessionView();
    g_ui.session = &g_session;
    g_ui.phase = WindowPhase::Busy;
    std::string error;
    if (!StartChild(Job::Session, {"--events", "--wait", "--player", follow, demo}, &error)) {
        g_session.Apply({kEventRefused, error});
        g_session.Finish(1);
        g_ui.phase = WindowPhase::Done;
    }
}

void StartCleanup() {
    if (IsChildRunning()) {
        return;
    }
    g_ui.isCleanup = true;
    g_ui.isDetailsOpen = false;
    g_ui.about.clear();
    g_ui.note.clear();
    g_ui.mapName.clear();
    g_session = SessionView();
    g_ui.session = &g_session;
    g_ui.phase = WindowPhase::Busy;
    std::string error;
    if (!StartChild(Job::Cleanup, {"--events", "--restore"}, &error)) {
        g_session.Apply({kEventRefused, error});
        g_session.Finish(1);
        g_ui.phase = WindowPhase::Done;
    }
}

// As the Windows launcher's --settings, which opens the file in Notepad.
void OpenSettings() {
    if (!g_hasGame) {
        g_ui.note = "CS2 isn't installed in any Steam library.";
        return;
    }
    if (!RunningCs2(g_game).empty()) {
        g_ui.note = "Close CS2 first: it writes " + g_game.settings + " whenever a setting changes, over any edit.";
        return;
    }
    if (!IsFile(g_game.settings)) {
        g_ui.note = "No settings yet: " + g_game.settings + " is written once CS2 plays a demo with the HUD.";
        return;
    }
    g_ui.note.clear();
    OpenPath(g_game.settings);
}

std::string DialogFolder() {
    if (!g_recent.empty()) {
        std::string folder = fs::path(Narrow(g_recent[0])).parent_path().string();
        if (IsFolder(folder)) {
            return folder;
        }
    }
    std::string replays = g_game.root + "/game/csgo/replays";
    return g_hasGame && IsFolder(replays) ? replays : g_home;
}

void SDLCALL OnDialogClosed(void*, const char* const* files, int) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_isDialogOpen = false;
    if (files != nullptr && files[0] != nullptr) {
        g_picked.push_back(files[0]);
    }
    Wake();
}

void PickDemo() {
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (g_isDialogOpen) {
            return;
        }
        g_isDialogOpen = true;
    }
    static const SDL_DialogFileFilter kFilters[] = {{"Demos", "dem"}, {"All files", "*"}};
    std::string folder = DialogFolder() + "/";
    SDL_ShowOpenFileDialog(OnDialogClosed, nullptr, g_window, kFilters, 2, folder.c_str(), false);
}

void CopyLog() {
    std::string text;
    for (const std::string& line : g_session.log) {
        text += line + "\n";
    }
    SDL_SetClipboardText(text.c_str());
}

void BackToReady() {
    g_ui.phase = WindowPhase::Ready;
    g_ui.note = geteuid() == 0 ? kRootNote : "";
    g_ui.session = nullptr;
    g_ui.isDetailsOpen = false;
    RefreshRecent();
    RefreshChecks();
}

void Do(const UiResult& result) {
    switch (result.action) {
        case UiAction::OpenDemo:
            PickDemo();
            break;
        case UiAction::PlayRecent:
            if (result.index >= 0 && result.index < (int)g_recentShown.size()) {
                StartPreview(g_recentShown[result.index]);
            }
            break;
        case UiAction::PlayAgain:
            StartSession(g_demo, g_follow);
            break;
        case UiAction::WatchOtherPlayer:
            StartPreview(g_demo);
            break;
        case UiAction::PreviewPick:
            if (result.index >= 0 && result.index < (int)g_session.previewPlayers.size()) {
                g_ui.selected = g_session.previewPlayers[(size_t)result.index].steamId;
            }
            break;
        case UiAction::PreviewPlay:
            if (!IsChildRunning()) {
                StartSession(g_demo, g_ui.selected != 0         ? std::to_string(g_ui.selected)
                                     : g_session.isPreviewReady ? "off"
                                                                : "auto");
            }
            break;
        case UiAction::Back:
            if (g_job == Job::Preview) {
                SendCommand(kCommandStop);
            }
            BackToReady();
            break;
        case UiAction::RetryCleanup:
        case UiAction::CleanUp:
            StartCleanup();
            break;
        case UiAction::Cancel:
            SendCommand(kCommandStop);
            break;
        case UiAction::AnswerYes:
            SendCommand(kCommandYes);
            g_session.question.clear();
            break;
        case UiAction::AnswerNo:
            SendCommand(kCommandNo);
            g_session.question.clear();
            break;
        case UiAction::FollowChanged:
            SaveFollow();
            break;
        case UiAction::PanelSettings:
            OpenSettings();
            break;
        case UiAction::OpenDataFolder: {
            std::string error;
            CreateFolderTree(Widen(g_data), &error);
            OpenPath(g_data);
            break;
        }
        case UiAction::About:
            g_ui.about = "cs-demo-ui " HUD_VERSION "\nProgram: " + g_program + "\nData: " + g_data +
                         "\nCS2: " + (g_hasGame ? g_game.root : std::string("not found")) + "\n";
            break;
        case UiAction::OpenRecordings:
            OpenPath(RecordingsFolder());
            break;
        case UiAction::CopyLog:
            CopyLog();
            break;
        case UiAction::OpenYouTube:
            OpenPath("https://www.youtube.com/@HOUNGOUNGAGNE69");
            break;
        case UiAction::OpenX:
            OpenPath("https://x.com/kauffinger");
            break;
        case UiAction::None:
            break;
    }
}

void OnDemoGiven(const std::string& path) {
    if (path.empty()) {
        return;
    }
    std::string demo = AbsolutePath(path);
    if (IsChildRunning()) {
        Remember(demo);
        g_ui.note = "One demo at a time: " + FileName(demo) + " waits in Recent.";
        return;
    }
    StartPreview(demo);
}

void OnDemosGiven(const std::vector<std::string>& paths) {
    for (size_t i = paths.size(); i-- > 1;) {
        AddRecent(&g_recent, Widen(AbsolutePath(paths[i])));
    }
    if (!paths.empty()) {
        OnDemoGiven(paths[0]);
    }
    RefreshRecent();
}

void OnWake() {
    std::vector<std::string> given, picked;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        given.swap(g_given);
        picked.swap(g_picked);
    }
    for (const std::string& path : given) {
        SDL_RestoreWindow(g_window);
        SDL_RaiseWindow(g_window);
        OnDemoGiven(path);
    }
    for (const std::string& path : picked) {
        StartPreview(AbsolutePath(path));
    }
    OnLines();
}

// --- One window per data folder: a second start hands its demo over a socket in the abstract namespace ---

sockaddr_un SocketAddress(socklen_t* length) {
    sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    // By the data folder too, so a test's window with another HOME never reaches the user's.
    uint64_t folder = 14695981039346656037ull;
    for (unsigned char c : g_data) {
        folder = (folder ^ c) * 1099511628211ull;
    }
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)folder);
    std::string name = "cs-demo-ui-window-" + std::to_string(getuid()) + "-" + hex;
    memcpy(address.sun_path + 1, name.data(), name.size());
    *length = (socklen_t)(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    return address;
}

bool HandToRunningWindow(const std::string& demo) {
    socklen_t length;
    sockaddr_un address = SocketAddress(&length);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (sockaddr*)&address, length) != 0) {
        if (fd >= 0) {
            close(fd);
        }
        return false;
    }
    std::string path = demo.empty() ? "" : AbsolutePath(demo);
    ssize_t written = write(fd, path.data(), path.size());
    (void)written;
    close(fd);
    return true;
}

void AcceptDemos(int listener) {
    while (true) {
        int fd = accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EINTR || errno == ECONNABORTED) {
                continue;
            }
            return;
        }
        std::string path;
        char buffer[4096];
        ssize_t read;
        while ((read = ::read(fd, buffer, sizeof(buffer))) > 0 && path.size() < 65536) {
            path.append(buffer, (size_t)read);
        }
        close(fd);
        {
            std::lock_guard<std::mutex> lock(g_lock);
            g_given.push_back(path);
        }
        Wake();
    }
}

// False: another window has it.
bool ListenForDemos(const std::string& demo) {
    socklen_t length;
    sockaddr_un address = SocketAddress(&length);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (HandToRunningWindow(demo)) {
            return false;
        }
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd >= 0 && bind(fd, (sockaddr*)&address, length) == 0 && listen(fd, 4) == 0) {
            std::thread(AcceptDemos, fd).detach();
            return true;
        }
        if (fd >= 0) {
            close(fd);
        }
    }
    return true;  // No socket: this window works alone.
}

// --- Drawing ---

void WriteDump() {
    static const char* const phases[] = {"ready", "preview", "busy", "done"};
    std::string items;
    for (const UiItem& item : g_drawn) {
        std::string text = item.text;
        std::replace(text.begin(), text.end(), '\t', ' ');
        std::replace(text.begin(), text.end(), '\n', ' ');
        char rect[96];
        snprintf(rect, sizeof(rect), "\t%.0f\t%.0f\t%.0f\t%.0f\t", item.x0, item.y0, item.x1, item.y1);
        items += item.kind + rect + text + "\n";
    }
    std::string mouse = "none";
    if (ImGui::IsMousePosValid()) {
        char where[64];
        snprintf(where, sizeof(where), "%.0f %.0f", ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y);
        mouse = where;
    }
    items = "mouse\t0\t0\t0\t0\t" + mouse + "\n" + items;
    if (items == g_lastDump) {
        return;
    }
    char head[96];
    snprintf(head, sizeof(head), "frame\t%u\t%llu\t%s\n", ++g_frame, (unsigned long long)SDL_GetTicks(),
             phases[(int)g_ui.phase]);
    std::string error;
    if (WriteFileAtomic(Widen(g_dumpPath), Widen(g_dumpPath + ".tmp"), head + items, &error)) {
        g_lastDump = items;
    } else {
        g_framesLeft = std::max(g_framesLeft, 1);
    }
}

constexpr uint64_t kFnv1aOffsetBasis = 14695981039346656037ull;
constexpr uint64_t kFnv1aPrime = 1099511628211ull;

uint64_t DrawHash(const ImDrawData* data) {
    uint64_t hash = kFnv1aOffsetBasis;
    auto mix = [&hash](const void* bytes, size_t size) {
        const unsigned char* p = (const unsigned char*)bytes;
        for (size_t i = 0; i < size; i++) {
            hash = (hash ^ p[i]) * kFnv1aPrime;
        }
    };
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        mix(list->VtxBuffer.Data, (size_t)list->VtxBuffer.Size * sizeof(ImDrawVert));
        mix(list->IdxBuffer.Data, (size_t)list->IdxBuffer.Size * sizeof(ImDrawIdx));
    }
    return hash;
}

void Render() {
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    g_ui.drawn = g_dumpPath.empty() ? nullptr : &g_drawn;
    UiResult result = DrawWindowUi(&g_ui);
    ImGui::Render();
    uint64_t hash = DrawHash(ImGui::GetDrawData());
    if (hash != g_lastDrawHash && g_settleFrames < 30) {
        g_framesLeft = std::max(g_framesLeft, 1);
        g_settleFrames++;
    }
    g_lastDrawHash = hash;
    ImGuiIO& io = ImGui::GetIO();
    SDL_SetRenderScale(g_renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    SDL_SetRenderDrawColor(g_renderer, 14, 16, 19, 255);
    SDL_RenderClear(g_renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), g_renderer);
    if (!g_picturePath.empty()) {
        SDL_Surface* picture = SDL_RenderReadPixels(g_renderer, nullptr);
        if (picture != nullptr) {
            SDL_SaveBMP(picture, g_picturePath.c_str());
            SDL_DestroySurface(picture);
        }
    }
    SDL_RenderPresent(g_renderer);
    if (!g_dumpPath.empty()) {
        WriteDump();
    }
    Do(result);
}

float ContentScale() {
    float scale = SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(g_window));
    return scale > 0.f ? scale : 1.f;
}

void FitWindow(float scale) {
    SDL_SetWindowSize(g_window, (int)(kWindowWidthDips * scale), (int)(kWindowHeightDips * scale));
}

// Logout or a signal: the launcher takes the line out of gameinfo.gi before the game goes too.
void StopForQuit() {
    if (!IsChildRunning()) {
        return;
    }
    SendCommand(kCommandStop);
    for (int i = 0; i < 80 && waitpid(g_child, nullptr, WNOHANG) == 0; i++) {
        SDL_Delay(100);
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> demos;
    for (int i = 1; i < argc; i++) {
        std::string argument = argv[i];
        if (argument == "--version") {
            printf("cs-demo-ui " HUD_VERSION "\n");
            return 0;
        }
        if (argument == "--help" || argument == "-h") {
            printf(
                "cs-demo-ui-window [demo.dem ...]: the cs-demo-ui window. A second start hands its demo to the "
                "first window.\n");
            return 0;
        }
        if (!argument.empty() && argument[0] != '-') {
            demos.push_back(argument);
        }
    }
    signal(SIGPIPE, SIG_IGN);
    g_home = Env("HOME");
    g_data = Narrow(HudDataFolder());
    if (!ListenForDemos(demos.empty() ? "" : demos[0])) {
        return 0;
    }

    g_program = FolderOfThisProgram();
    g_dumpPath = Env("HUD_DEV_WINDOW_DUMP");
    g_picturePath = Env("HUD_DEV_WINDOW_PICTURE");
    std::string text, error;
    std::string configFolder = Env("XDG_CONFIG_HOME").empty() ? g_home + "/.config" : Env("XDG_CONFIG_HOME");
    if (ReadFile(configFolder + "/cs-demo-ui/cs-demo-ui.ini", &text, &error)) {
        g_config = ParseLauncherConfig(text);
    }
    std::string root = g_config.game;
    std::vector<std::string> steams = SteamFolders(g_home);
    if (root.empty()) {
        FindSteamApp(steams, "730", "Counter-Strike Global Offensive", "game/cs2.sh", &root);
    }
    if (!root.empty()) {
        g_game = MakeLinuxGame(root);
        g_hasGame = IsFile(g_game.script);
    }

    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    SDL_SetHint(SDL_HINT_APP_ID, "cs-demo-ui");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "cs-demo-ui-window: SDL can't start: %s\n", SDL_GetError());
        return 1;
    }
    g_wakeEvent = SDL_RegisterEvents(1);
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    scale = scale > 0.f ? scale : 1.f;
    g_window = SDL_CreateWindow("cs-demo-ui", (int)(kWindowWidthDips * scale), (int)(kWindowHeightDips * scale),
                                SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    g_renderer = g_window != nullptr ? SDL_CreateRenderer(g_window, nullptr) : nullptr;
    if (g_renderer == nullptr) {
        fprintf(stderr, "cs-demo-ui-window: can't open a window: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(g_renderer, 1);
    scale = ContentScale();
    FitWindow(scale);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    SetUpWindowFonts();
    SetUpWindowStyle(scale);
    ImGui_ImplSDL3_InitForSDLRenderer(g_window, g_renderer);
    ImGui_ImplSDLRenderer3_Init(g_renderer);

    std::string recentText;
    if (ReadFile(RecentPath(), &recentText, &error)) {
        g_recent = ParseRecent(recentText);
    }
    LoadFollow();
    RefreshRecent();
    RefreshChecks();
    if (geteuid() == 0) {
        g_ui.note = kRootNote;
    }
    SDL_ShowWindow(g_window);
    OnDemosGiven(demos);

    Uint64 nextChecks = SDL_GetTicks() + kChecksMilliseconds;
    bool isRunning = true;
    while (isRunning) {
        bool isTyping = io.WantTextInput;
        Uint64 now = SDL_GetTicks();
        Sint32 timeout = g_framesLeft > 0 ? 0 : isTyping ? 50 : (Sint32)(nextChecks > now ? nextChecks - now : 0);
        SDL_Event event;
        std::vector<std::string> dropped;
        bool hasEvent = SDL_WaitEventTimeout(&event, timeout);
        while (hasEvent) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            Redraw();
            if (event.type == g_wakeEvent) {
                OnWake();
            } else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr) {
                dropped.push_back(event.drop.data);
            } else if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                scale = ContentScale();
                SetUpWindowStyle(scale);
                FitWindow(scale);
            } else if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                if (g_job == Job::Preview) {
                    SendCommand(kCommandStop);
                    isRunning = false;
                } else if (g_job != Job::None) {
                    SDL_MinimizeWindow(g_window);
                } else {
                    isRunning = false;
                }
            } else if (event.type == SDL_EVENT_QUIT) {
                StopForQuit();
                isRunning = false;
            }
            hasEvent = SDL_PollEvent(&event);
        }
        OnDemosGiven(dropped);
        if (SDL_GetTicks() >= nextChecks) {
            nextChecks = SDL_GetTicks() + kChecksMilliseconds;
            if ((g_ui.phase == WindowPhase::Ready || g_ui.phase == WindowPhase::Preview) && g_job != Job::Session) {
                RefreshChecks();
            }
        }
        bool isMinimized = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MINIMIZED) != 0;
        if (!isRunning || isMinimized || (g_framesLeft == 0 && !isTyping)) {
            continue;
        }
        g_framesLeft = g_framesLeft > 0 ? g_framesLeft - 1 : 0;
        Render();
    }

    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(g_window);
    SDL_Quit();
    // A session still running carries on without the window, and still cleans up when CS2 closes.
    _exit(0);
}
