#include "window_model.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

#include "text.h"

int ScorePercent(int part, int whole) { return whole > 0 ? (int)((200LL * part + whole) / (2LL * whole)) : 0; }

bool ParseScore(const std::string& text, WindowScore* score) {
    WindowScore parsed;
    std::istringstream stream(text);
    stream >> parsed.accurate >> parsed.firstShots >> parsed.tagged >> parsed.pooledAccurate >>
        parsed.pooledFirstShots >> parsed.pooledDemos;
    if (!stream || parsed.firstShots <= 0 || parsed.accurate < 0 || parsed.accurate > parsed.firstShots) {
        return false;
    }
    std::getline(stream >> std::ws, parsed.owner);
    *score = parsed;
    return true;
}

int WindowStats::Get(const char* key, int missing) const {
    for (const auto& value : values) {
        if (value.first == key) {
            return value.second;
        }
    }
    return missing;
}

void WindowStats::Apply(const std::string& line) {
    std::istringstream stream(line);
    std::string key;
    stream >> key;
    if (key == "weapon") {
        WindowWeapon weapon;
        stream >> weapon.firstShots >> weapon.accurate;
        std::getline(stream >> std::ws, weapon.name);
        if (stream || !weapon.name.empty()) {
            weapons.push_back(weapon);
            isKnown = true;
        }
        return;
    }
    int value = 0;
    if (stream >> value) {
        values.push_back({key, value});
        isKnown = true;
    }
}

void SessionView::Apply(const EventLine& event) {
    const std::string& kind = event.kind;
    if (kind == kEventStat) {
        stats.Apply(event.text);
        return;
    }
    if (kind == kEventPreviewPlayer) {
        PreviewPlayer player;
        if (ParsePreviewPlayerLine(event.text, &player)) {
            previewPlayers.push_back(player);
        }
        return;
    }
    if (kind == kEventPreviewYou) {
        previewYou = strtoull(event.text.c_str(), nullptr, 10);
        return;
    }
    if (kind == kEventPreviewReady) {
        isPreviewReady = true;
        previewMap = event.text;
        return;
    }
    if (kind == kEventScore) {
        hasScore = ParseScore(event.text, &score);
        return;
    }
    if (kind == kEventBreakdown) {
        breakdown = event.text;
        return;
    }
    log.push_back(event.text);
    if (kind != kEventWait) {
        wait.clear();
    }
    if (kind != kEventQuestion) {
        question.clear();
    }
    if (kind == kEventWait) {
        wait = event.text;
    } else if (kind == kEventQuestion) {
        question = event.text;
    } else if (kind == kEventWarning) {
        warnings.push_back(event.text);
    } else if (kind == kEventRefused) {
        refusals.push_back(event.text);
    } else if (kind == kEventInstalled) {
        isInstalled = true;
    } else if (kind == kEventRunning) {
        isRunning = true;
    } else if (kind == kEventHud) {
        isHudRunning = true;
    } else if (kind == kEventClosed) {
        isClosed = true;
    } else if (kind == kEventHistoryReading) {
        history = History::Reading;
        historyText = event.text;
    } else if (kind == kEventHistoryReady) {
        history = History::Ready;
        historyText = event.text;
    } else if (kind == kEventHistoryOff) {
        history = History::Off;
        historyText = event.text;
    } else if (kind == kEventClean) {
        isClean = true;
    } else if (kind == kEventNotClean) {
        problems.push_back(event.text);
    } else if (kind == kEventSummary) {
        summary.push_back(event.text);
    } else if (kind == kEventPractise) {
        practise = Trim(event.text);
    } else if (kind == kEventPooled) {
        pooled = Trim(event.text);
    } else if (kind == kEventRecordings) {
        hasRecordings = true;
    }
}

void SessionView::Finish(int code) {
    isFinished = true;
    exitCode = code;
    wait.clear();
    question.clear();
}

static std::string RefusalText(std::string text) {
    for (const char* prefix : {"Error: ", "Not starting: "}) {
        if (text.rfind(prefix, 0) == 0) {
            text = text.substr(strlen(prefix));
        }
    }
    size_t word = text.find(' ');
    bool isPlainWord = word != std::string::npos && word > 0;
    for (size_t i = 0; isPlainWord && i < word; i++) {
        isPlainWord = text[i] >= 'a' && text[i] <= 'z';
    }
    if (isPlainWord) {
        text[0] = (char)(text[0] - 'a' + 'A');
    }
    return text;
}

std::vector<WindowRow> ProgressRows(const SessionView& view, const std::string& game) {
    std::vector<WindowRow> rows;
    for (const std::string& refusal : view.refusals) {
        rows.push_back({RowMark::Problem, RefusalText(refusal)});
    }
    if (!view.wait.empty()) {
        rows.push_back({RowMark::Busy, view.wait});
    }
    if (view.isHudRunning) {
        rows.push_back({RowMark::Done, "HUD running in " + game});
    } else if (view.isRunning) {
        rows.push_back({RowMark::Busy, game + " is loading the demo"});
    } else if (view.isInstalled && view.refusals.empty()) {
        rows.push_back({RowMark::Busy, "Starting " + game});
    } else if (view.wait.empty() && view.refusals.empty()) {
        rows.push_back({RowMark::Busy, "Getting ready"});
    }
    if (view.history == SessionView::History::Reading) {
        rows.push_back({RowMark::Busy, "Reading the whole demo"});
    } else if (view.history == SessionView::History::Off) {
        rows.push_back({RowMark::Warning, view.historyText});
    }
    for (const std::string& warning : view.warnings) {
        rows.push_back({RowMark::Warning, warning});
    }
    if (view.isClosed && !view.isFinished) {
        rows.push_back({RowMark::Busy, "Removing the HUD"});
    }
    return rows;
}

std::vector<WindowRow> OutcomeRows(const SessionView& view, const std::string& game, bool isCleanup) {
    std::vector<WindowRow> rows;
    if (!view.problems.empty()) {
        for (const std::string& problem : view.problems) {
            rows.push_back({RowMark::Problem, problem});
        }
        return rows;
    }
    if (!view.refusals.empty()) {
        for (const std::string& refusal : view.refusals) {
            rows.push_back({RowMark::Problem, RefusalText(refusal)});
        }
        return rows;
    }
    if (view.exitCode == 0 && view.isClean) {
        rows.push_back({RowMark::Done, game + " is back to normal."});
    } else if (view.exitCode == 0) {
        rows.push_back({RowMark::Done, "Done."});
    } else if (!view.isRunning && !isCleanup) {
        rows.push_back({RowMark::Warning, "Stopped before " + game + " started."});
    } else {
        rows.push_back({RowMark::Problem, "Stopped with an error: see Details."});
    }
    return rows;
}

bool NeedsCleanup(const SessionView& view) { return !view.problems.empty() || view.exitCode == 2; }

std::vector<std::string> SummaryRows(const SessionView& view) {
    std::vector<std::string> rows;
    for (const std::string& line : view.summary) {
        rows.push_back(Trim(line));
    }
    for (const std::string* line : {&view.practise, &view.pooled}) {
        if (!line->empty()) {
            rows.push_back(*line);
        }
    }
    return rows;
}

std::string MapDisplayName(const std::string& map) {
    std::string name = map;
    size_t underscore = name.find('_');
    if (underscore != std::string::npos && underscore <= 3) {
        name = name.substr(underscore + 1);
    }
    for (char& c : name) {
        if (c == '_') {
            c = ' ';
        }
    }
    if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') {
        name[0] = (char)(name[0] - 'a' + 'A');
    }
    return name;
}
