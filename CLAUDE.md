# cs-demo-ui

A CS2 demo HUD for Linux: a counter-strafe panel inside CS Demo Manager's server plugin (a git subtree at `plugin/`),
drawn by a Vulkan layer, a launcher with its window, and Go/Python demo tools. Accuracy is the product: a change to
what the HUD measures ships with proof, a numbered finding in `docs/validation.md` with its numbers.

## Build and check

- `linux/build.sh` builds the plugin, Vulkan layer, history reader, launcher and window into `out/linux`; `--test`
  also runs the unit tests, under ASan and UBSan.
- `tools/check.sh` runs every CI step (`.github/workflows/build.yml`): run it before a push.
- `python3 -I tools/format.py` formats our C++ with clang-format 23. CI fails on unformatted files.
- `linux/package.sh` builds the release in CS2's Steam Runtime (sniper) SDK; release-linux.yml runs it.

## Conventions

- Commit and push when the user asks. Other sessions edit this checkout at the same time: stage only your own paths,
  hunk by hunk, and leave their files as they are.
- LF line endings. Python writes with `newline="\n"`.
- Prose (docs, comments, UI text) is short and plain: only what the reader needs.
- Panel look: CS2's flat Panorama HUD, text and thin lines, no playful styling. The user rejected boxes, rounded cards,
  glows and pills as "Claude UI".
- A tool call stops at 10 minutes. Start game runs and long jobs in the background and wait with Monitor.

## Game runs

- Every launch of the game needs the user's OK for that run.
- Real-launcher runs: point XDG_DATA_HOME at a scratch folder (the user's own `~/.local/share/cs-demo-ui` stays
  untouched), feed stdin from a FIFO and write `stop` to it to end the run (the launcher reads stdin only with
  `--events`), pass `-- -sw -width 1600 -height 900`.
- The plugin's log: `game/bin/linuxsteamrt64/csdm.log` in CS2's folder.

## CS2 behaviour that cost time

- CS2 calls a convar's change callback with its default at registration, so a default can't signal a user choice.
- A change callback gets CS2's own reference to the convar, not our CConVar object: give each convar its own callback
  rather than comparing addresses. Settings code needs an in-game check; unit tests and golden don't reach it.
- Persistent convars given as launch options (`+fps_max 40`) get saved into the Steam account's shared vcfg.
- The visible toolbar is CS2's; the plugin's own shows only after `csdm_ui`. CS2's play button is
  SetDemoTimeScale(1) + SetPaused(false).
- `spec_player` takes numbers only. A backward `demo_gototick` logs a keyframe tick first, then the target.
- Demos older than build 14089 don't load on current CS2.
- A CS2 update that needs a HUD compat fix can break the demo parser too: also run `hud-history` on a demo recorded
  on the new build (1.41.9.7's `fixed8` fields, finding 62).

## Where things are

`docs/linux.md` (install, how it works, logs), `docs/development.md` (build, checks, tools, release),
`docs/validation.md` (findings and proof), `docs/measurement-spec.md` (what is measured), `docs/history.md` (graph
history after seeks), `docs/shot-report.md`, `docs/how-to-use.md` (user guide), `UPSTREAM.md` (subtree sync). The
site's report page: `tools/webreport` (build and equality check), `site/src/lib/report`. `csgo-plugin/` is the CS:GO
panel's source, kept for a later Linux port and not built.
