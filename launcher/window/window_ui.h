#pragma once

#include <string>
#include <vector>

#include "config.h"
#include "window_model.h"

inline constexpr float kWindowWidthDips = 560.f;
inline constexpr float kWindowHeightDips = 640.f;

enum class WindowPhase { Ready, Preview, Busy, Done };

struct RecentItem {
    std::string name;
    std::string detail;
};

struct WindowChecks {
    bool isKnown = false;
    bool isSteamRunning = false;
    bool isCs2Running = false;
};

struct UiItem {
    std::string kind;
    std::string text;
    float x0, y0, x1, y1;
};

struct WindowUi {
    WindowPhase phase = WindowPhase::Ready;
    bool isCleanup = false;
    std::string demoName;
    std::string mapName;
    std::string game = "CS2";
    const SessionView* session = nullptr;
    std::vector<RecentItem> recent;
    WindowChecks checks;
    FollowMode follow = FollowMode::Auto;
    char player[32] = {};
    // The player picked on the preview, 0 none.
    uint64_t selected = 0;
    std::string note;
    std::string about;
    bool isDetailsOpen = false;
    std::vector<UiItem>* drawn = nullptr;
};

enum class UiAction {
    None,
    OpenDemo,
    PlayRecent,
    PlayAgain,
    Back,
    RetryCleanup,
    Cancel,
    AnswerYes,
    AnswerNo,
    FollowChanged,
    PanelSettings,
    CleanUp,
    OpenDataFolder,
    About,
    OpenRecordings,
    CopyLog,
    OpenYouTube,
    OpenX,
    PreviewPick,
    PreviewPlay,
    WatchOtherPlayer,
};

struct UiResult {
    UiAction action = UiAction::None;
    int index = 0;
};

// After ImGui::CreateContext.
void SetUpWindowFonts();
void SetUpWindowStyle(float dpiScale);
// One frame, between ImGui::NewFrame and ImGui::Render.
UiResult DrawWindowUi(WindowUi* ui);
