package main

import (
	"testing"

	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
)

func liveCollector() *collector {
	return &collector{firstTick: 10, liveTicks: map[int]bool{11: true, 12: true},
		tracks: map[uint64]*track{1: {records: []record{{flags: recordPresent}, {flags: recordPresent}, {}},
			liveFirstTeam: 2, liveLastTeam: 3}},
		kills: []collectedKill{{isLive: false}, {isLive: true}}}
}

func TestLiveTicksAreTheMatchWhenNoFreezeTimeEnds(t *testing.T) {
	c := liveCollector()
	c.markLiveAsMatch()
	got := c.tracks[1]
	for i, want := range []uint8{recordPresent, recordPresent | recordInMatch, 0} {
		if got.records[i].flags != want {
			t.Errorf("record %d has flags %d, not %d", i, got.records[i].flags, want)
		}
	}
	if got.entry.firstTeam != 2 || got.entry.lastTeam != 3 {
		t.Errorf("teams %d and %d, not 2 and 3", got.entry.firstTeam, got.entry.lastTeam)
	}
	if c.kills[0].entry.flags&killInMatch != 0 || c.kills[1].entry.flags&killInMatch == 0 {
		t.Error("only the live kill is in the match")
	}
}

func TestLiveTicksDontCountAfterAFreezeTime(t *testing.T) {
	c := liveCollector()
	c.isMatchStarted = true
	c.markLiveAsMatch()
	if c.tracks[1].records[1].flags != recordPresent || c.tracks[1].entry.firstTeam != 0 || c.kills[1].entry.flags != 0 {
		t.Error("a demo with a freeze time changed")
	}
}

func TestFreeForAllHasNoTeammates(t *testing.T) {
	a, b, other := &common.Player{Team: 2}, &common.Player{Team: 2}, &common.Player{Team: 3}
	for value, want := range map[string]bool{"": true, "false": true, "true": false, "1": false} {
		conVars := map[string]string{"mp_teammates_are_enemies": value}
		if isTeammate(a, b, conVars) != want || isTeammate(a, other, conVars) {
			t.Errorf("mp_teammates_are_enemies %q", value)
		}
	}
}

func TestModesWithoutRounds(t *testing.T) {
	for _, c := range []struct {
		conVars map[string]string
		want    bool
	}{
		{map[string]string{}, true},
		{map[string]string{"game_type": "0", "game_mode": "1", "mp_respawn_on_death_t": "false"}, true},
		{map[string]string{"game_type": "0", "game_mode": "2"}, true},
		{map[string]string{"game_type": "1", "game_mode": "2"}, false},
		{map[string]string{"game_type": "1", "game_mode": "0"}, false},
		{map[string]string{"game_type": "0", "game_mode": "0", "mp_respawn_on_death_ct": "true"}, false},
	} {
		if hasRounds(c.conVars) != c.want {
			t.Errorf("%v: not %v", c.conVars, c.want)
		}
	}
}
