# CS:GO plugin

The counter-strafe panel in CS:GO, from the time this project also ran on Windows. It isn't built: the code is kept
for a port to CS:GO's Linux build, which would need a Linux build of these files and a way to draw in place of the
Direct3D 9 hooks below. Upstream's CS:GO server plugin (`main.cpp`, `utils.*`, `plugin.h`, `cdll_int.h`,
`game_ui.h`, copied from CS Demo Manager's `csgo-server-plugin` at cdb45a82) plus `hud_csgo.cpp`, which reads the
spectated player each tick and draws the panel with ImGui on Direct3D 9. The panel's own code is
`plugin/cs2-server-plugin`'s (`hud_panel.cpp` and what it needs), built here for 32-bit with CS:GO's weapon table.

Shown so far: weapon, limit, speed, state word, distance to the limit, bar, speed graph, key lanes, shot marks with
their verdicts and the mark at a shot that did damage, the shot row, hit marks, and TAGGED with the slow-down. The
panel drags with the left button once the cursor is free; its place isn't saved. Not yet: the hit's "+N ms" (the aim
punch model is unchecked for CS:GO), graph history after seeks, the menu, saved settings. Checked against the demo in `docs/validation.md`, findings 63 and 64; the limit measured in the game, 65.

- **Switches:** the panel's switches are console variables under CS2's names (`hud_settings.h`), not saved. The shot
  row is folded away by default, as in CS2: `hud_shot_info 1` opens it.
- **128 ticks:** the rules' windows (no stop within 0.5 s, the fresh penalty's 4 s, the burst gap) are counted at 64
  ticks and scaled by the demo's tick interval (`HudScaledTicks`); the graph keeps 10 s at 128 ticks.
- **Hits:** CS:GO drops `m_flVelocityModifier` and the health on the damage's own tick and recovers the modifier at
  0.5 a second (CS2: two ticks later, 0.4), so the impact mark goes on the drop. Fire doesn't slow, so it gets no mark.
- **Speed:** `m_vecVelocity` as it arrives from the demo (a receive proxy). The client rewrites the entity's own field
  after the update on about 5% of moving ticks.
- **Shots:** from `weapon_fire`, judged a tick late so all of a tick's events are in; by the magazine if the game
  events can't be had. GOTV demos leave a gun picked up from the ground without an owner, and its clip, last shot
  time, penalty and recoil index stop updating: about 1 shot in 10 shows only in `weapon_fire`, and those shots have
  no penalty to judge by (no RECOVERING from it). The shot report does the same.
- **Damage mark:** a gun's `player_hurt` on an enemy, on the shot's tick, that took health (as CS2's history file).
- **Missed ticks:** at 128 ticks a frame can read two; the panel marks the gap and leaves timing across it unknown.
- **Snapshot every other tick:** GOTV can record every second tick (FACEIT's 128-tick demos). The panel takes the
  commonest step between updates as the demo's, and only a longer one is a gap. Timing then comes in steps of two
  ticks, and a stop between two snapshots shows at the later one.
- **Keys:** older demos (protocol 13813 and before, of those tried) don't record `m_nOldButtons`; the panel notices
  that the field never arrives and hides the key lanes.
- **Camera:** a GOTV demo's camera follows the recorded caster. A left click in the game turns "Caster Camera
  Control" off and moves to the next player (sometimes a free view first: click again, then space for first person);
  the camera then stays on that player, across seeks, and on their body after they die. From the console:
  `spec_autodirector 0` before `spec_player <number>` (numbers only; a name does nothing). The panel finds the
  player by the camera's position in their eyes; the one already followed may trail by up to 72 units.

- **What it ran with:** a 32-bit Windows DLL (`hud-csgo.dll`, static runtime, no WebSocket client) built against
  hl2sdk's csgo branch, the submodule `deps/hl2sdk`, with json and ImGui from the CS2 plugin's. The launcher copied it
  as `csgo/addons/cs_demo_ui.dll` with a `cs_demo_ui.vdf` naming `addons/cs_demo_ui` and started CS:GO with
  `-insecure +playdemo <demo>`; the plugin deleted the `.vdf` itself. The last version with that build is in git
  history, before the commit that removed Windows support.
- **Test runs:** `hud_csgo_script.txt` next to the game holds console commands the plugin sends one by one;
  `hud_wait N` waits for tick N, `hud_shot NAME` saves the frame as `hud_shot_NAME.bmp`, `hud_sleep MS` waits,
  `hud_now CMD` sends a command with no wait after it (key presses), `hud_unhide NAME` makes a development-only
  variable settable (`weapon_accuracy_logging`, finding 65). With `HUD_CSV=1` it writes `hud_csgo.csv`,
  `hud_csgo_shots.csv` and `hud_csgo_timing.csv`.

What the port had to learn is in the comments of `hud_csgo.cpp`: the Direct3D functions need detours, part of
hl2sdk's client and engine interfaces doesn't match the final game, and the spectated player comes from the camera
position.
