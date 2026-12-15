# Linux

The panel in the native Linux CS2, on Vulkan. CS2 demos only: the CS:GO plugin and Smart App Control's part are Windows'. Everything else in the [guide](how-to-use.md) applies, the window included.

## Install

```bash
sudo pacman -S --needed base-devel git python vulkan-headers go sdl3     # Arch, CachyOS
linux/build.sh --test
linux/install.sh
```

Debian, Ubuntu: `build-essential git python3 libvulkan-dev golang libsdl3-dev`. Without Go everything but `hud-history` builds: the panel works, but has no kill, death and bad-shot steps, no summary, and an empty graph after a seek. Without SDL3 there's no window: cs-demo-ui works from a terminal.

Build on the PC that plays, or an older distribution: the libraries need a glibc at least as new as the one they were built with.

`linux/install.sh --uninstall` removes it.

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

## Checks

| | |
|---|---|
| `linux/build.sh --test` | The unit tests, under AddressSanitizer and UBSan |
| `tests/linux/launcher_check.sh` | The launcher from start to end, on a made-up Steam and CS2, then a session through the window with no screen |
| `tools/linux_layer_check/build.sh` | The panel, drawn through the real Vulkan loader and the layer, and clicked through SDL events, without CS2. Pictures in `out/linux-check` |
