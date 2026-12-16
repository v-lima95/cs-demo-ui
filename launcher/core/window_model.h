#pragma once

#include <string>
#include <vector>

#include "events.h"
#include "match_stats.h"

struct WindowScore {
    int accurate = 0;
    int firstShots = 0;
    int tagged = 0;
    int pooledAccurate = 0;
    int pooledFirstShots = 0;
    int pooledDemos = 0;
    std::string owner;
};

bool ParseScore(const std::string& text, WindowScore* score);
int ScorePercent(int part, int whole);

struct WindowWeapon {
    std::string name;
    int firstShots = 0;
    int accurate = 0;
};

// The followed player's match, from the "stat" events (match_stats.h).
struct WindowStats {
    bool isKnown = false;
    std::vector<std::pair<std::string, int>> values;
    std::vector<WindowWeapon> weapons;

    int Get(const char* key, int missing = 0) const;
    void Apply(const std::string& line);
};

struct SessionView {
    enum class History { None, Reading, Ready, Off };

    std::vector<std::string> log;
    bool isInstalled = false;
    bool isRunning = false;
    bool isHudRunning = false;
    bool isClosed = false;
    bool isClean = false;
    bool hasRecordings = false;
    History history = History::None;
    std::string historyText;
    std::string wait;
    std::string question;
    std::vector<std::string> warnings;
    std::vector<std::string> refusals;
    std::vector<std::string> problems;
    std::vector<std::string> summary;
    std::string practise;
    std::string pooled;
    std::string breakdown;
    bool hasScore = false;
    WindowStats stats;
    // --preview: the demo's players, and the signed-in account's SteamID64.
    std::vector<PreviewPlayer> previewPlayers;
    uint64_t previewYou = 0;
    bool isPreviewReady = false;
    std::string previewMap;
    WindowScore score;
    bool isFinished = false;
    int exitCode = -1;

    void Apply(const EventLine& event);
    void Finish(int code);
};

enum class RowMark { Done, Busy, Warning, Problem };

struct WindowRow {
    RowMark mark;
    std::string text;
};

std::vector<WindowRow> ProgressRows(const SessionView& view, const std::string& game);

std::vector<WindowRow> OutcomeRows(const SessionView& view, const std::string& game, bool isCleanup);

bool NeedsCleanup(const SessionView& view);

std::vector<std::string> SummaryRows(const SessionView& view);

std::string MapDisplayName(const std::string& map);
