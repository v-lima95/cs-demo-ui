#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "history_test_file.h"
#include "hud_history_file.h"
#include "match_stats.h"
#include "summary.h"
#include "window_model.h"

namespace {

HudFileKill Kill(int tick, int killer, int victim, int round, uint16_t flags) {
    HudFileKill kill;
    kill.tick = tick;
    kill.killer = killer;
    kill.victim = victim;
    kill.round = round;
    kill.flags = flags;
    kill.distance = 500.f;
    kill.weapon = "AK-47";
    return kill;
}

std::vector<TestPlayer> MatchPlayers() {
    std::vector<HudFileRecord> records(10);
    for (HudFileRecord& record : records) {
        record.isPresent = true;
        record.isAlive = true;
    }
    std::vector<HudFileRecord> shooting = records;
    shooting[2].shots = 1;
    shooting[5].isHit = true;
    shooting[6].shots = 1;
    shooting[6].isInMatch = false;
    return {{1, 1, "ct player", shooting, kHudTeamCt, kHudTeamT},
            {2, 2, "t player", records, kHudTeamT, kHudTeamCt},
            {3, 3, "coach", records, 0, 0}};
}

std::vector<HudFileKill> MatchKills() {
    return {Kill(101, 0, 1, 0, 0),  // warmup: left out
            Kill(103, 0, 1, 1, kHudKillInMatch | kHudKillHeadshot), Kill(107, 1, 0, 2, kHudKillInMatch),
            Kill(108, -1, 0, 2, kHudKillInMatch)};  // a fall
}

}  // namespace

TEST_CASE("match stats: kills, deaths, opening duels, shots and hits taken in the match") {
    std::string path =
        WriteTestFile("hud_test_match_stats.hudhist", TestFileBytes(100, 10, MatchPlayers(), {}, MatchKills()));
    HudHistoryFile file;
    std::string error;
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    MatchStats stats = SummarizeMatch(file, 0, {});
    CHECK(stats.rounds == 2);
    CHECK(stats.kills == 1);
    CHECK(stats.deaths == 2);
    CHECK(stats.headshots == 1);
    CHECK(stats.openingKills == 1);
    CHECK(stats.openingDeaths == 1);
    CHECK(stats.shots == 1);
    CHECK(stats.shotsHitEnemy == -1);
    CHECK(stats.hitsTaken == 1);
    CHECK(stats.killDistanceMeters == 13);

    std::vector<PreviewPlayer> players = PreviewPlayers(file);
    REQUIRE(players.size() == 2);
    CHECK(players[0].name == "ct player");
    CHECK(players[0].team == kHudTeamCt);
    CHECK(players[0].kills == 1);
    CHECK(players[0].deaths == 2);
    CHECK(players[1].name == "t player");
    CHECK(players[1].kills == 1);
    CHECK(players[1].deaths == 1);
    std::remove(path.c_str());
}

TEST_CASE("match stats: deathmatch kills have no round, so no opening duels or multi-kill rounds") {
    std::vector<HudFileKill> kills = {Kill(103, 0, 1, 0, kHudKillInMatch), Kill(105, 0, 1, 0, kHudKillInMatch)};
    std::string path =
        WriteTestFile("hud_test_deathmatch_stats.hudhist", TestFileBytes(100, 10, MatchPlayers(), {}, kills));
    HudHistoryFile file;
    std::string error;
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    MatchStats stats = SummarizeMatch(file, 0, {});
    CHECK(stats.kills == 2);
    CHECK(stats.rounds == 0);
    CHECK(stats.openingKills == 0);
    CHECK(stats.multiKillRounds[2] == 0);
    std::remove(path.c_str());
}

TEST_CASE("match stats: a preview line and a stat line read back in the window") {
    PreviewPlayer player;
    player.steamId = 76561198000000000ull;
    player.team = kHudTeamT;
    player.kills = 21;
    player.deaths = 18;
    player.assists = 7;
    player.name = "a name with spaces";
    PreviewPlayer back;
    REQUIRE(ParsePreviewPlayerLine(PreviewPlayerLine(player), &back));
    CHECK(back.steamId == player.steamId);
    CHECK(back.team == kHudTeamT);
    CHECK(back.assists == 7);
    CHECK(back.name == "a name with spaces");

    MatchStats stats;
    stats.kills = 3;
    stats.shotsHitEnemy = -1;
    stats.weapons.push_back({7, "AK-47", 10, 8});
    SessionView view;
    for (const std::string& line : MatchStatLines(stats)) {
        view.Apply({kEventStat, line});
    }
    CHECK(view.stats.isKnown);
    CHECK(view.stats.Get("kills") == 3);
    CHECK(view.stats.Get("shots_hit_enemy", 0) == -1);
    CHECK(view.stats.Get("missing", 5) == 5);
    REQUIRE(view.stats.weapons.size() == 1);
    CHECK(view.stats.weapons[0].name == "AK-47");
    CHECK(view.stats.weapons[0].accurate == 8);
    CHECK(view.log.empty());
}

TEST_CASE("match stats: progress.csv gets a column for each, the weapons in one") {
    DemoSummary summary;
    summary.firstShots = 4;
    summary.accurate = 3;
    MatchStats stats;
    stats.kills = 18;
    stats.weapons.push_back({7, "AK-47", 10, 8});
    stats.weapons.push_back({1, "Desert Eagle", 2, 1});
    std::string header = ProgressCsvHeader();
    std::string row = ProgressCsvRow("2026-12-16", "a.dem", "de_dust2", 1, summary, &stats);
    std::string empty = ProgressCsvRow("2026-12-16", "a.dem", "de_dust2", 1, summary);
    auto commas = [](const std::string& text) { return std::count(text.begin(), text.end(), ','); };
    CHECK(commas(row) == commas(header));
    CHECK(commas(empty) == commas(header));
    CHECK(header.find(",kills,") != std::string::npos);
    CHECK(header.find(",bad_duel_shots,weapons,core_shots,core_shots_accurate,core_accurate_static,") !=
          std::string::npos);
    CHECK(row.find(",AK-47:10:8;Desert Eagle:2:1,0,0,0,0,0\n") != std::string::npos);
    CHECK(PoolProgress(header + row, 1, "b.dem", 5).accurate == 3);
}

TEST_CASE("match stats: every shot of the bad-shot guns judged by its record, other guns left out") {
    std::vector<HudFileRecord> records(10);
    for (HudFileRecord& record : records) {
        record.isPresent = true;
        record.isAlive = true;
        record.hasVelocity = true;
        record.itemDef = 7;
        record.pawnIndex = 100;
        record.isOnGround = 1;
        record.isScoped = 0;
        record.weaponMode = 0;
        record.isCrouched = 0;
    }
    auto shot = [](int tick, uint16_t itemDef, float move, uint16_t flags = 1) {
        TestShot s = {0, tick, itemDef, flags, {}};
        for (float& v : s.values) {
            v = std::nanf("");
        }
        s.values[0] = 0.00641f + move;
        s.values[1] = 0.0006f;
        s.values[2] = 0.f;
        s.values[3] = move;
        s.values[4] = 0.f;
        s.values[5] = 0.00641f;
        return s;
    };
    // 108: a landing tick in a demo without Extra, which the record can't judge: the speed rule, 150 u/s, MOVING.
    std::vector<TestShot> shots = {shot(102, 7, 0.f), shot(103, 7, 0.05f), shot(104, 7, 0.f), shot(106, 4, 0.f),
                                   shot(108, 7, 0.f, 0)};
    records[7].isOnGround = 0;
    records[8].vx = 150.f;
    records[4].vx = 0.32f * 215.f;  // the AK's max speed: perfect
    for (const TestShot& s : shots) {
        records[(size_t)(s.tick - 100)].shots = 1;
        records[(size_t)(s.tick - 100)].itemDef = s.itemDef;
    }
    std::vector<TestPlayer> players = {{1, 1, "a", records, kHudTeamCt, kHudTeamCt}};
    std::string path = WriteTestFile("hud_test_core_shots.hudhist", TestFileBytes(100, 10, players, shots));
    HudHistoryFile file;
    std::string error;
    REQUIRE_MESSAGE(file.Open(path.c_str(), &error), error);
    MatchStats stats = SummarizeMatch(file, 0, {});
    CHECK(stats.shots == 5);
    CHECK(stats.coreShots == 4);
    CHECK(stats.coreShotsAccurate == 2);
    CHECK(stats.coreAccurateStatic == 1);
    CHECK(stats.coreAccurateMoving == 0);
    CHECK(stats.coreAccuratePerfect == 1);
    std::remove(path.c_str());
}
