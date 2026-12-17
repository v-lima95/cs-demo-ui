# Development

Building, checking and releasing cs-demo-ui. For using it: [README](../README.md) and [how-to-use.md](how-to-use.md).

## Build

What to install, by distribution: [README](../README.md#build-it-yourself). Then:

```bash
linux/build.sh --test
```

It fetches missing submodules, builds the plugin, the Vulkan layer, the history reader, the launcher and the window into `out/linux`, and with `--test` runs the unit tests under AddressSanitizer and UBSan. `linux/install.sh` installs that build for your user.

| Output | Notes |
|---|---|
| `out/linux/libserver.so` | The plugin ([`hud.mk`](../plugin/cs2-server-plugin/hud.mk) builds it with upstream's `Makefile` lists). |
| `out/linux/libcs_demo_ui_vulkan_layer.so` | The Vulkan layer that draws the panel. |
| `out/linux/hud-history` | History reader. Same bytes on any machine. Built without the demo parser's network code; the build fails if any is left ([`tools/history/build.sh`](../tools/history/build.sh)). |
| `out/linux/cs-demo-ui` | Launcher. |
| `out/linux/cs-demo-ui-window` | The launcher's window, on SDL3. Built when SDL3 is installed. |

## Check

```bash
tools/check.sh
```

Every check CI runs ([build.yml](../.github/workflows/build.yml)), in CI's order: formatting, `gofmt`, `go vet` and `go test`, the build and unit tests, the history reader's Go modules against the notices, the launcher end to end on a made-up Steam ([`launcher_check.sh`](../tests/linux/launcher_check.sh)), the Python tests and `THIRD-PARTY-NOTICES.md`. Run it before a push.

[Actionlint](../.github/workflows/workflows.yml) checks the workflows when a workflow changes. Documentation in `docs/` triggers [site.yml](../.github/workflows/site.yml). [report.yml](../.github/workflows/report.yml) compares the report page's WebAssembly with the native tools when the report sources or dependencies change.

**Formatting** (CI checks it): our files only, with clang-format 23, the major pinned in `tools/requirements-format.txt`. The system's is used when its major matches; `--install` otherwise fetches the pinned one into `out/clang-format`:

```bash
python3 -I tools/format.py --install
```

Go code: `gofmt -w`.

| Folder | Contents |
|---|---|
| `plugin/` | Fork of CS Demo Manager's CS2 server plugin (MIT, © AkiVer), with its history. Syncing: [UPSTREAM.md](../UPSTREAM.md). |
| `launcher/` | `cs-demo-ui` (`launcher/linux`, with `launcher/core`): installs the plugin for one `-insecure` session, then removes it; `cs-demo-ui-window`, its window (`launcher/linux/window.cpp`, drawing in `launcher/window`). [launcher/README.md](../launcher/README.md). |
| `linux/` | The build, install and release scripts. |
| `shared/` | What the plugin and the launcher both use: the names and log lines they agree on (`hud_contract.h`), `gameinfo.gi` editing, file and text helpers. |
| `csgo-plugin/` | The CS:GO panel's source, from the Windows version, kept for a later Linux port and not built ([csgo-plugin/README.md](../csgo-plugin/README.md)). |
| `site/` | The website: Astro, Tailwind and one React island (the shot-timing graph). The guide and validation pages render `docs/how-to-use.md` and `docs/validation.md`. `npm ci`, then `npm run dev`; `npm run build` writes `site/dist`; Cloudflare Workers Builds deploys it from `main` with `npx wrangler deploy` (`site/wrangler.jsonc`). `.npmrc` installs only releases at least 3 days old. |

## Tools

| Tool | Does |
|---|---|
| Per-tick logs | `HUD_CSV=1` env var or `hud_csv 1`. Writes next to `csdm.log` (`game/bin/linuxsteamrt64`): `hud-ticks.csv` (spectated player, incl. first-shot counts `round_accurate`…`demo_total`), `hud-players.csv`, `hud-shots.csv`, `hud-undrawn.csv`, and in slow motion `hud-frames.csv`. |
| `out/obj/linux/hud_tests --replay [--spikes] hud-ticks.csv` | Replays a logged run with the networked velocity hidden and scores the position fallback against it, without CS2. `--index file.hudhist` dumps a history file's shot index. |
| [`tools/linux_layer_check`](../tools/linux_layer_check/build.sh) | The panel drawn through the real Vulkan loader and the layer, clicked through SDL events, without CS2. Pictures in `out/linux-check`. |
| [`tools/history`](../tools/history/main.go) | Builds `hud-history`. `tools/compare_graph.py` checks a graph rebuilt after a seek ([history.md](history.md)). |
| Validation | HUD log vs an independent parser (`tools/reference`, demoinfocs-golang) on [`validation/corpus.json`](../validation/corpus.json): [validation.md](validation.md). |
| Shot report | `python3 -I tools/shot_report.py manifest.json`: per shot and duel, over the line or not, how early, who won; tables and charts per demo group and player. `tools/watch_list.py` turns chosen duels into a playlist. [shot-report.md](shot-report.md). |
| Weapon speeds | From CS2's weapon data. [`weapons.yml`](../.github/workflows/weapons.yml) checks nightly and proposes changes on `weapons/update`. By hand (commit ≥ 3 days old): `python3 -I tools/gen_weapon_speeds.py --commit <GameTracking-CS2 sha>`. |
| [`tools/webreport`](../tools/webreport/build.mjs) | Offline report tests. `node tools/webreport/build.mjs` builds `history.wasm` (tools/history for the browser, without network code) and `rules.wasm` (the plugin's shot index and the launcher's summary) into `out/webreport`. For `--browser`, also run `npm run build:report-preview` in `site/` to build the local page in `out/report-preview`. `node tools/webreport/check.mjs [--browser] a.dem` proves the page equal to the native tools ([validation.md](validation.md), 71). |
| [`third_party.py`](../tools/third_party.py) | Writes `THIRD-PARTY-NOTICES.md` (CI checks it's current) and each release's SBOM. `go-check` checks `hud-history` links exactly the listed Go modules (licences in `tools/history/licences`). |

## Release

Only [`release-linux.yml`](../.github/workflows/release-linux.yml) builds release files, never a local machine. Versions are tagged `linux-v`:

```bash
git tag linux-v1.17.1-1
git push origin linux-v1.17.1-1
```

Or a draft from `main`, tagged on publishing: `gh workflow run release-linux.yml -f version=1.17.1-1`. It builds `cs-demo-ui-<version>-linux-x64.tar.gz` with [`linux/package.sh`](../linux/package.sh) in CS2's Steam Runtime (sniper) SDK, runs `tests/linux/launcher_check.sh` on it, attests it, writes `SHA256SUMS.txt` and the notes, and saves a **draft**. Review, then publish on GitHub. Its `README.txt` is [release-readme-linux.txt](release-readme-linux.txt). More: [linux.md](linux.md#build-it-yourself).
