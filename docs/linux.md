# Linux

The panel in the native Linux CS2, on Vulkan. CS2 demos only: the CS:GO plugin and Smart App Control's part are Windows'. Everything else in the [guide](how-to-use.md) applies, the window included. This fork publishes the Linux release; Windows releases are [kauffinger/cs-demo-ui](https://github.com/kauffinger/cs-demo-ui/releases)'s.

## Install

1. Download [`cs-demo-ui-linux-x64.tar.gz`](https://github.com/v-lima95/cs-demo-ui-linux/releases/latest/download/cs-demo-ui-linux-x64.tar.gz), the latest release. Older ones: [releases page](https://github.com/v-lima95/cs-demo-ui-linux/releases).
2. Extract it and run `./install.sh` in its folder.

It installs for your user, no root needed: a menu entry that opens `.dem` files, and the `cs-demo-ui` command in `~/.local/bin`. Any distribution with glibc 2.31 or newer, as CS2's own runtime: nothing else to install. `./install.sh --uninstall` removes it; recordings, settings and `progress.csv` stay. To update, install the new one over it.

`SHA256SUMS.txt` on the release page lists every file's SHA-256, and each file has a GitHub build attestation: `gh attestation verify cs-demo-ui-linux-x64.tar.gz -R v-lima95/cs-demo-ui-linux`.

## Build it yourself

```bash
sudo pacman -S --needed base-devel git python vulkan-headers go sdl3     # Arch, CachyOS
linux/build.sh --test
linux/install.sh
```

Debian 13, Ubuntu 25.04: `build-essential git python3 libvulkan-dev golang libsdl3-dev pkg-config`. Fedora: `gcc-c++ make git python3 vulkan-headers golang SDL3-devel pkgconf-pkg-config`. openSUSE Tumbleweed: the same, with `go` for `golang`. What each is for: [README](../README.md#build-it-yourself). Without Go everything but `hud-history` builds: the panel works, but has no kill, death and bad-shot steps, no summary, and an empty graph after a seek. Without SDL3 there's no window: cs-demo-ui works from a terminal.

This build needs a glibc at least as new as the one it was built with, and SDL3 installed. `linux/install.sh --uninstall` removes it.

The release is built by [`release-linux.yml`](../.github/workflows/release-linux.yml) with `linux/package.sh <version>`, in CS2's Steam Runtime (sniper) SDK image with Docker: the plugin and layer are built for the runtime they load in, SDL3 and the C++ runtime are linked in, and a check refuses anything needing a glibc newer than 2.31. Two builds give the same bytes.

## Use

Open **cs-demo-ui** from the menu, or open a `.dem` file with it: the window works as on Windows ([Watch a demo](how-to-use.md#watch-a-demo)). **Open demo…** starts in the last demo's folder, at first in CS2's `replays`.

From a terminal:

```bash
cs-demo-ui match.dem
cs-demo-ui match.dem --player 76561198000000000 -- -sw -width 1280 -height 720
cs-demo-ui --restore
```

Start Steam first and close CS2: cs-demo-ui starts it with `-insecure`, as CS2 can't join VAC servers with the panel in it. To play, close CS2 and start it from Steam.

`~/.config/cs-demo-ui/cs-demo-ui.ini` can set `game`, `player` and `recordings`.

## How it differs from Windows

| | Windows | Linux |
|---|---|---|
| Drawing | The plugin hooks Direct3D 11 | A Vulkan layer, `libcs_demo_ui_vulkan_layer.so`, builds the ImGui frame and calls the plugin to draw in it ([`hud_layer_bridge.h`](../plugin/cs2-server-plugin/hud_layer_bridge.h)) |
| Mouse | Window procedure | SDL event filter ([`overlay_linux.cpp`](../plugin/cs2-server-plugin/overlay_linux.cpp)) |
| Reading the game's memory safely | SEH | `process_vm_readv` |
| Launcher | `launcher/src` | [`launcher/linux`](../launcher/linux), with the same `launcher/core` |
| Window | `cs-demo-ui.exe`, Direct3D 11 | `cs-demo-ui-window`, SDL3, the same drawing ([`window_ui.cpp`](../launcher/window/window_ui.cpp)) |
| Starting CS2 | `cs2.exe` | Steam Linux Runtime (sniper) and `cs2.sh`, as CS Demo Manager does |

Like on Windows, a session adds one line to `gameinfo.gi` and the folder `game/csgo/cs_demo_ui`, and removes both when CS2 closes. After a crash the next start, or `--restore`, does.

## If no panel shows

- `game/bin/linuxsteamrt64/csdm.log`: the plugin. No file: CS2 didn't load it.
- `game/bin/linuxsteamrt64/csdm-vulkan.log`: the layer. No file: the Vulkan loader didn't load it.
- `~/.local/share/cs-demo-ui/game.log`: what CS2 and the Vulkan loader printed.

## What it leaves

In `~/.local/share/cs-demo-ui` (`$XDG_DATA_HOME/cs-demo-ui` if set):

- `app`: the program, from `install.sh`. `install.sh --uninstall` removes it, with the menu entry, the `.dem` association and the commands in `~/.local/bin`, and leaves the rest of this list.
- `history`: the five newest history files (about 70 MB per hour of match); the next start removes older ones.
- `recent.txt` and `window.ini`: the window's recent demos and camera choice.
- `progress.csv`: a row per demo and player. A rerun replaces its row.
- `game.log`, `history.log` and `repair.log`: what CS2, `hud-history` and the demo repair printed last time. `session.lock` keeps two sessions from running at once.
- `playable`: a copy of a demo whose name CS2 can't open, while it plays. Removed after.

In CS2's folder, none of which loads anything: `game/bin/linuxsteamrt64/csdm.log`, `game/bin/linuxsteamrt64/csdm-vulkan.log` and `game/csgo/cfg/csdm_settings.json`.

`startmovie` recordings are moved out of the plugin folder to `~/Videos/cs-demo-ui`, or to `recordings` in `~/.config/cs-demo-ui/cs-demo-ui.ini`.

## Checks

| | |
|---|---|
| `linux/build.sh --test` | The unit tests, under AddressSanitizer and UBSan |
| `tests/linux/launcher_check.sh` | The launcher from start to end, on a made-up Steam and CS2, then a session through the window with no screen, then install and uninstall. `out/linux-release` as argument checks `linux/package.sh`'s build |
| `tools/linux_layer_check/build.sh` | The panel, drawn through the real Vulkan loader and the layer, and clicked through SDL events, without CS2. Pictures in `out/linux-check`. `out/linux-release` as argument checks the release's layer |
