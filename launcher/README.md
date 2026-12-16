# cs-demo-ui (the launcher)

Plays a CS2 demo with the cs-demo-ui HUD: installs the plugin and its Vulkan layer for one session and removes everything it added when the game closes. `cs-demo-ui --help` lists the options. The code: [`linux/`](linux/), with what doesn't depend on the system in [`core/`](core/).

- `~/.config/cs-demo-ui/cs-demo-ui.ini` sets `game`, `player` and `recordings` ([`core/config.h`](core/config.h)); the command line wins.
- `--player` reaches the plugin as `HUD_FOLLOW_PLAYER`. `auto` is the account signed in to Steam; `none` works as `off`; any case.
- `--settings` prints where the panel's settings are.
- One session at a time: `session.lock` in the data folder keeps a second one from starting.

## What it does

1. **Finds CS2** from `--game`, `game` in the ini, or Steam's `libraryfolders.vdf` (app 730), and the Steam Linux Runtime (sniper) that runs it.
2. **Refuses to start** when it runs as root; the demo isn't a CS2 demo; Steam doesn't run or CS2 does (with `--wait` it waits instead); `gameinfo.gi` has CS Demo Manager's plugin line.
3. **Makes the demo playable** ([finding 57](../docs/validation.md)): `hud-history -repair-to` writes a copy CS2 won't crash on to `playable` in the data folder; a path CS2 can't open gets a link with a plain name. History and summary read the original. The copy goes when the session ends.
4. **Installs,** each file through a temp file and a rename, `gameinfo.gi`'s line last and only into the file it was worked out from:
   1. `game/csgo/cs_demo_ui/bin/linuxsteamrt64/libserver.so`.
   2. `game/csgo/cs_demo_ui/vulkan/libcs_demo_ui_vulkan_layer.so` and its implicit-layer manifest, which the game finds through `VK_ADD_IMPLICIT_LAYER_PATH` (`XDG_DATA_DIRS` for older loaders).
   3. One line in `game/csgo/gameinfo.gi`, directly above `Game csgo`: `Game	csgo/cs_demo_ui	// cs-demo-ui session <id>`.
5. **Reads the graph's history** ([docs/history.md](../docs/history.md)) while CS2 starts: `hud-history` writes `history/<demo>-<hash>.hudhist` in the data folder, which the same demo reuses (the hash covers the reader too), and CS2 gets the path in `HUD_HISTORY_FILE`. One still running when CS2 closes is stopped and its file removed.
6. **Starts CS2** through the runtime's `_v2-entry-point` and `game/cs2.sh` with `-insecure -novid +cl_demo_predict 2 +playdemo <demo>`, as CS Demo Manager does. TrueView (`+cl_demo_predict 2`, which the panel follows) comes only with a history file; `-- +cl_demo_predict 0` turns it off. The demo's folder, CS2's and the data folder are shared with the runtime's container.
7. **Watches** `csdm.log` until no CS2 from that folder runs.
8. **Restores:** removes only its own line from `gameinfo.gi`, even if Steam changed the file meanwhile, moves `startmovie` recordings out, then removes the plugin folder without following links inside it.

`stop` on stdin or Ctrl+C closes CS2 and restores. After a crash, the next start or `--restore` does. The plugin also removes the line on load, and before quitting without `-insecure` ([UPSTREAM.md](../UPSTREAM.md)).

The window's messages: [`core/status.h`](core/status.h), [`core/summary.h`](core/summary.h), [`core/match_stats.h`](core/match_stats.h).

## The window: cs-demo-ui-window

[`linux/window.cpp`](linux/window.cpp) on SDL3, with the drawing in [`window/window_ui.cpp`](window/window_ui.cpp) (Dear ImGui, like the panel). It runs the launcher as a child:

- `cs-demo-ui --events --preview <demo>` when a demo is dropped: reads it and lists its map and players to pick from.
- `cs-demo-ui --events --wait --player <who> <demo>` for each session. `--events` prints every line as `<kind>\t<text>`, the text being the terminal's line ([`core/events.h`](core/events.h)); [`core/window_model.h`](core/window_model.h) turns them into the window's rows and stats. Stdin takes `stop`.
- `--restore` backs the window's ⋯ menu; **Panel settings** opens the file with `xdg-open`.

Closing it while a session runs minimizes it. A second start hands its demo to the first window over an abstract Unix socket named by the user and the data folder. It keeps `recent.txt` (the last five demos) and `window.ini` (the camera choice) in the data folder.

For development: `HUD_DEV_WINDOW_DUMP` names a file that gets what each frame drew, `HUD_DEV_WINDOW_PICTURE` a BMP that gets the last frame, and `HUD_DEV_WINDOW_AUTOPLAY` presses **Play** once the players are listed. With `SDL_VIDEO_DRIVER=offscreen`, [`tests/linux/launcher_check.sh`](../tests/linux/launcher_check.sh) runs a session through the window with no screen.

## What it leaves

The data folder is `~/.local/share/cs-demo-ui` (`$XDG_DATA_HOME/cs-demo-ui` if set). The list: [docs/linux.md](../docs/linux.md#what-it-leaves).

## Design choices

- **Folder `csgo/cs_demo_ui`:** a name nothing else uses, so a sweep can't delete another tool's folder.
- **An implicit Vulkan layer,** as CS Demo Manager found CS2 to crash with an explicit one (`VK_INSTANCE_LAYERS`).

## Tests

- **Unit tests** (`tests/`): the launcher's core, the summary and match stats, the window's model.
- **[`tests/linux/launcher_check.sh`](../tests/linux/launcher_check.sh):** the launcher from start to end on a made-up Steam and CS2, a session through the window, install and uninstall.
- **Plugin loaded without `-insecure`:** by hand, on a throwaway offline account only.
