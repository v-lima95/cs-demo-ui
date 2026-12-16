#include "match_stats.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

#include "hud_history_store.h"
#include "hud_kills.h"
#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_weapon.h"

namespace {

constexpr float kMetersPerUnit = 0.0254f;  // an inch, as tools/shotreport counts

bool IsJudged(HudShotVerdict verdict) {
    return verdict != HudShotVerdict::Borderline && verdict != HudShotVerdict::Unknown;
}

// The speed rule, where the record can't judge a shot (a landing tick without Extra, finding 42): speed and ground at
// the shot's tick, against the limit of the mode the record says it was fired in. A shooter dying on the tick: the
// tick before's state.
struct ShotSpeed {
    bool isKnown = false;
    float speed = 0.f;
    HudWeaponLimit limit;
    int isOnGround = -1;
};

ShotSpeed SpeedOf(const HudFileShot& shot, const HudFileRecord& record, const HudFileRecord* before) {
    ShotSpeed out;
    const HudFileRecord& at = shot.isShooterDying && before != nullptr ? *before : record;
    out.limit = HudWeaponLimitOf(FindHudWeapon(shot.itemDef), shot.record.mode, shot.record.mode);
    if (!out.limit.showsThreshold || !at.hasVelocity || out.limit.maxSpeed <= 0.f) {
        return out;
    }
    HudFileRecord alive = at;
    alive.isAlive = true;
    out.isKnown = true;
    out.speed = HudFileSpeed(alive);
    out.isOnGround = at.isOnGround;
    return out;
}

HudShotVerdict SpeedVerdict(const ShotSpeed& speed) {
    return speed.isKnown ? HudShotVerdictFor(speed.speed, speed.limit.threshold, speed.isOnGround)
                         : HudShotVerdict::Unknown;
}

constexpr const char* kWeaponsAfter = "bad_duel_shots";

std::string WeaponName(uint16_t itemDef) {
    const HudWeapon* weapon = FindHudWeapon(itemDef);
    return weapon != nullptr ? HudWeaponDisplayName(weapon->className) : "item " + std::to_string(itemDef);
}

}  // namespace

MatchStats SummarizeMatch(const HudHistoryFile& file, int player, const std::vector<HudIndexedBurst>& bursts) {
    MatchStats s;
    if (!file.IsOpen() || player < 0 || player >= file.PlayerCount()) {
        return s;
    }

    // Shots and hits taken, on the ticks in the match.
    std::map<int, HudShotVerdict> burstStarts;
    for (const HudIndexedBurst& burst : bursts) {
        burstStarts[burst.tick] = burst.verdict;
    }
    HudFileRecord previous;
    int previousTick = -1;
    std::vector<bool> inMatch((size_t)(file.LastTick() - file.FirstTick() + 1), false);
    constexpr int kChunkTicks = 8192;
    std::vector<HudFileRecord> records;
    for (int from = file.FirstTick(); from <= file.LastTick(); from += kChunkTicks) {
        int to = std::min(from + kChunkTicks - 1, file.LastTick());
        if (!file.Read(player, from, to, &records)) {
            break;
        }
        for (size_t i = 0; i < records.size(); i++) {
            const HudFileRecord& record = records[i];
            int tick = from + (int)i;
            bool hasPrevious = previousTick == tick - 1;
            HudFileRecord before = previous;
            previous = record;
            previousTick = tick;
            if (!record.isInMatch || !record.isPresent) {
                continue;
            }
            inMatch[(size_t)(from - file.FirstTick()) + i] = true;
            s.shots += record.shots;
            s.hitsTaken += record.isHit && record.isAlive ? 1 : 0;
            int count = 0;
            const HudFileShot* shot = record.shots > 0 ? file.ShotAt(player, tick, &count) : nullptr;
            for (int k = 0; k < count; k++) {
                if (!HudIsDuelGun(shot[k].itemDef)) {
                    continue;
                }
                HudShotVerdict verdict = HudShotVerdict::Unknown;
                auto start = burstStarts.find(tick);
                if (k == 0 && start != burstStarts.end()) {
                    verdict = start->second;
                } else {
                    const HudFileRecord* last = hasPrevious ? &before : nullptr;
                    HudShotGame game = HudJudgeFileShot(shot[k], record, last, file.TickInterval());
                    verdict = game.isJudged ? game.verdict : SpeedVerdict(SpeedOf(shot[k], record, last));
                }
                if (IsJudged(verdict)) {
                    s.coreShots++;
                    if (verdict == HudShotVerdict::Accurate) {
                        s.coreShotsAccurate++;
                        ShotSpeed speed = SpeedOf(shot[k], record, hasPrevious ? &before : nullptr);
                        float share = speed.isKnown ? speed.speed / speed.limit.maxSpeed : 0.f;
                        (share <= kStaticShare   ? s.coreAccurateStatic
                         : share < kPerfectShare ? s.coreAccurateMoving
                                                 : s.coreAccuratePerfect)++;
                    }
                }
            }
        }
    }
    if (file.HasShotTable() && file.Version() >= 7) {
        s.shotsHitEnemy = 0;
        for (const HudFileShot& shot : file.Shots()) {
            int at = shot.tick - file.FirstTick();
            if (shot.player == player && at >= 0 && at < (int)inMatch.size() && inMatch[(size_t)at]) {
                s.shotsHitEnemy += shot.hitsEnemy == 1 ? 1 : 0;
            }
        }
    }

    // Kills, deaths and rounds.
    std::map<int, int> killsInRound;
    std::map<int, const HudFileKill*> firstOfRound;
    std::vector<float> distances;
    for (const HudFileKill& kill : file.Kills()) {
        if ((kill.flags & kHudKillInMatch) == 0) {
            continue;
        }
        s.rounds = std::max(s.rounds, kill.round);
        if (HudIsReviewedKill(kill) && (kill.flags & kHudKillTeamKill) == 0 && kill.round > 0) {
            auto first = firstOfRound.find(kill.round);
            if (first == firstOfRound.end() || kill.tick < first->second->tick) {
                firstOfRound[kill.round] = &kill;
            }
        }
        if (kill.victim == player) {
            s.deaths++;
        }
        if (kill.assister == player && kill.killer != player) {
            s.assists++;
            s.flashAssists += (kill.flags & kHudKillFlashAssist) != 0 ? 1 : 0;
        }
        if (kill.killer != player || kill.victim == player) {
            continue;
        }
        if ((kill.flags & kHudKillTeamKill) != 0) {
            s.teamKills++;
            continue;
        }
        s.kills++;
        s.headshots += (kill.flags & kHudKillHeadshot) != 0 ? 1 : 0;
        s.wallbangs += (kill.flags & kHudKillWallbang) != 0 ? 1 : 0;
        s.throughSmoke += (kill.flags & kHudKillThroughSmoke) != 0 ? 1 : 0;
        s.noScope += (kill.flags & kHudKillNoScope) != 0 ? 1 : 0;
        s.blindKills += (kill.flags & kHudKillAttackerBlind) != 0 ? 1 : 0;
        if (kill.round > 0) {
            killsInRound[kill.round]++;
        }
        if (kill.distance >= 0.f && std::isfinite(kill.distance)) {
            distances.push_back(kill.distance);
        }
    }
    for (const auto& [round, kills] : killsInRound) {
        (void)round;
        if (kills >= 2) {
            s.multiKillRounds[std::min(kills, 5)]++;
        }
    }
    for (const auto& [round, kill] : firstOfRound) {
        (void)round;
        s.openingKills += kill->killer == player ? 1 : 0;
        s.openingDeaths += kill->victim == player ? 1 : 0;
    }
    if (!distances.empty()) {
        std::sort(distances.begin(), distances.end());
        s.killDistanceMeters = (int)std::lround(distances[distances.size() / 2] * kMetersPerUnit);
    }

    // First shots by weapon, and the bad shots the control panel steps through.
    for (const HudIndexedBurst& burst : bursts) {
        if (!burst.isInMatch || !IsJudged(burst.verdict)) {
            continue;
        }
        auto weapon = std::find_if(s.weapons.begin(), s.weapons.end(),
                                   [&](const WeaponFirstShots& w) { return w.itemDef == burst.itemDef; });
        if (weapon == s.weapons.end()) {
            s.weapons.push_back({burst.itemDef, WeaponName(burst.itemDef), 0, 0});
            weapon = s.weapons.end() - 1;
        }
        weapon->firstShots++;
        weapon->accurate += burst.verdict == HudShotVerdict::Accurate ? 1 : 0;
    }
    std::stable_sort(s.weapons.begin(), s.weapons.end(),
                     [](const WeaponFirstShots& a, const WeaponFirstShots& b) { return a.firstShots > b.firstShots; });
    s.badDuelShots = (int)HudDuelBadShotTicks(bursts, file.Kills(), player, file.TickInterval()).size();
    return s;
}

std::vector<std::string> MatchStatLines(const MatchStats& s) {
    std::vector<std::string> lines;
    auto add = [&](const char* key, int value) { lines.push_back(std::string(key) + " " + std::to_string(value)); };
    add("rounds", s.rounds);
    add("kills", s.kills);
    add("deaths", s.deaths);
    add("assists", s.assists);
    add("headshots", s.headshots);
    add("wallbangs", s.wallbangs);
    add("through_smoke", s.throughSmoke);
    add("no_scope", s.noScope);
    add("blind_kills", s.blindKills);
    add("flash_assists", s.flashAssists);
    add("team_kills", s.teamKills);
    add("opening_kills", s.openingKills);
    add("opening_deaths", s.openingDeaths);
    for (int n = 2; n <= 5; n++) {
        add(("rounds_" + std::to_string(n) + "k").c_str(), s.multiKillRounds[n]);
    }
    add("kill_distance_m", s.killDistanceMeters);
    add("shots", s.shots);
    add("shots_hit_enemy", s.shotsHitEnemy);
    add("hits_taken", s.hitsTaken);
    add("bad_duel_shots", s.badDuelShots);
    add("core_shots", s.coreShots);
    add("core_shots_accurate", s.coreShotsAccurate);
    add("core_accurate_static", s.coreAccurateStatic);
    add("core_accurate_moving", s.coreAccurateMoving);
    add("core_accurate_perfect", s.coreAccuratePerfect);
    for (const WeaponFirstShots& weapon : s.weapons) {
        lines.push_back("weapon " + std::to_string(weapon.firstShots) + " " + std::to_string(weapon.accurate) + " " +
                        weapon.name);
    }
    return lines;
}

std::string MatchCsvColumns() {
    std::string columns;
    for (const std::string& line : MatchStatLines(MatchStats())) {
        std::string key = line.substr(0, line.find(' '));
        columns += "," + key + (key == kWeaponsAfter ? ",weapons" : "");
    }
    return columns;
}

std::string MatchCsvFields(const MatchStats& stats) {
    std::string weapons;
    for (const WeaponFirstShots& weapon : stats.weapons) {
        std::string name = weapon.name;
        for (char& c : name) {
            c = c == ',' || c == ';' || c == ':' || c == '\n' || c == '\r' ? ' ' : c;
        }
        weapons += (weapons.empty() ? "" : ";") + name + ":" + std::to_string(weapon.firstShots) + ":" +
                   std::to_string(weapon.accurate);
    }
    std::string fields;
    for (const std::string& line : MatchStatLines(stats)) {
        if (line.rfind("weapon ", 0) != 0) {
            fields += "," + line.substr(line.find(' ') + 1);
            if (line.substr(0, line.find(' ')) == kWeaponsAfter) {
                fields += "," + weapons;
            }
        }
    }
    return fields;
}

std::vector<PreviewPlayer> PreviewPlayers(const HudHistoryFile& file) {
    std::vector<PreviewPlayer> players;
    for (int i = 0; i < file.PlayerCount(); i++) {
        const HudFilePlayer& entry = file.Players()[(size_t)i];
        // From version 10 a player who never played in the match (a coach, one who left in warmup) has no team.
        if (file.Version() >= 10 && entry.firstTeam == 0) {
            continue;
        }
        PreviewPlayer player;
        player.steamId = entry.steamId;
        player.team = entry.firstTeam;
        player.name = entry.name;
        // As SummarizeMatch counts: every death in the match, a fall or the bomb too.
        for (const HudFileKill& kill : file.Kills()) {
            if ((kill.flags & kHudKillInMatch) == 0) {
                continue;
            }
            bool isTeamKill = (kill.flags & kHudKillTeamKill) != 0;
            player.kills += kill.killer == i && kill.victim != i && !isTeamKill ? 1 : 0;
            player.deaths += kill.victim == i ? 1 : 0;
            player.assists += kill.assister == i && kill.killer != i ? 1 : 0;
        }
        players.push_back(player);
    }
    std::stable_sort(players.begin(), players.end(), [](const PreviewPlayer& a, const PreviewPlayer& b) {
        return a.team != b.team ? a.team > b.team : a.kills > b.kills;
    });
    return players;
}

std::string PreviewPlayerLine(const PreviewPlayer& p) {
    std::string name = p.name;
    std::replace(name.begin(), name.end(), '\n', ' ');
    std::replace(name.begin(), name.end(), '\r', ' ');
    return std::to_string(p.steamId) + " " + std::to_string(p.team) + " " + std::to_string(p.kills) + " " +
           std::to_string(p.deaths) + " " + std::to_string(p.assists) + " " + name;
}

bool ParsePreviewPlayerLine(const std::string& line, PreviewPlayer* player) {
    std::istringstream stream(line);
    PreviewPlayer parsed;
    stream >> parsed.steamId >> parsed.team >> parsed.kills >> parsed.deaths >> parsed.assists;
    if (!stream) {
        return false;
    }
    std::getline(stream >> std::ws, parsed.name);
    *player = parsed;
    return true;
}
