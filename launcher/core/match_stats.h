#pragma once

// A player's match from the history file, for the window: the players before a demo plays, and the followed player's
// stats after CS2 closes. Counts over the file by the HUD's own rules; nothing here measures anew.

#include <cstdint>
#include <string>
#include <vector>

#include "hud_history_file.h"
#include "hud_shot_index.h"

constexpr float kStaticShare = 0.03f;
constexpr float kPerfectShare = 0.30f;

struct WeaponFirstShots {
    uint16_t itemDef = 0;
    std::string name;
    int firstShots = 0;  // judged: AT LIMIT and UNKNOWN left out
    int accurate = 0;
};

struct MatchStats {
    int rounds = 0;
    int kills = 0;
    int deaths = 0;
    int assists = 0;
    int headshots = 0;
    int wallbangs = 0;
    int throughSmoke = 0;
    int noScope = 0;
    int blindKills = 0;
    int flashAssists = 0;
    int teamKills = 0;
    int openingKills = 0;
    int openingDeaths = 0;
    int multiKillRounds[6] = {};  // [n]: rounds with n kills, n from 2 to 5
    int killDistanceMeters = -1;  // median
    int shots = 0;
    int shotsHitEnemy = -1;  // -1: the file doesn't say (before version 7)
    int hitsTaken = 0;
    int badDuelShots = 0;
    // Every judged shot of the bad-shot guns (HudIsDuelGun: the rifles and the Desert Eagle), and those ACCURATE: a
    // burst's first by its burst verdict, the rest by Rule V. AT LIMIT and UNKNOWN left out.
    int coreShots = 0;
    int coreShotsAccurate = 0;
    // The accurate ones by speed at the shot, as a share of the gun's max speed in the mode it fired in: up to
    // kStaticShare static, under kPerfectShare moving, from it to the limit (0.34) perfect.
    int coreAccurateStatic = 0;
    int coreAccurateMoving = 0;
    int coreAccuratePerfect = 0;
    std::vector<WeaponFirstShots> weapons;  // most first shots first
};

MatchStats SummarizeMatch(const HudHistoryFile& file, int player, const std::vector<HudIndexedBurst>& bursts);

// "key value" lines, and "weapon <first shots> <accurate> <name>" lines, for the "stat" event.
std::vector<std::string> MatchStatLines(const MatchStats& stats);

// progress.csv's columns after the first-shot counts: each "key value" line's key, with "weapons" (each gun as
// "name:first shots:accurate", separated by ";") right after bad_duel_shots, where the first prototype put it last.
std::string MatchCsvColumns();
std::string MatchCsvFields(const MatchStats& stats);

struct PreviewPlayer {
    uint64_t steamId = 0;  // 0: a bot
    int team = 0;          // the team the player started the match on, kHudTeamT or kHudTeamCt; 0 unknown
    int kills = 0;
    int deaths = 0;
    int assists = 0;
    std::string name;
};

// The match's players, by team, then kills.
std::vector<PreviewPlayer> PreviewPlayers(const HudHistoryFile& file);

std::string PreviewPlayerLine(const PreviewPlayer& player);
bool ParsePreviewPlayerLine(const std::string& line, PreviewPlayer* player);
