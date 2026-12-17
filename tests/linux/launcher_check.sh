#!/usr/bin/env bash
# The launcher from start to end on a made-up Steam: a stand-in for the Steam runtime and for CS2, which checks what it
# was given. After linux/build.sh: tests/linux/launcher_check.sh. On linux/package.sh's build:
# tests/linux/launcher_check.sh out/linux-release
set -uo pipefail
cd "$(dirname "$0")/../.."
built=${1:-out/linux}
box=$(mktemp -d)
trap 'kill $steam 2>/dev/null; rm -rf "$box"' EXIT
export HOME=$box/home
unset XDG_DATA_HOME XDG_CONFIG_HOME XDG_DATA_DIRS DISPLAY WAYLAND_DISPLAY PRESSURE_VESSEL_FILESYSTEMS_RW
steamapps=$HOME/.local/share/Steam/steamapps
root="$steamapps/common/Counter-Strike Global Offensive"
bin=$root/game/bin/linuxsteamrt64
csgo=$root/game/csgo
app=$box/app
data=$HOME/.local/share/cs-demo-ui
demos=$box/disk/Área
failures=0
check() {
    if [ "$2" = "$3" ]; then echo "ok   $1"; else
        echo "FAIL $1: expected \"$3\", got \"$2\""
        failures=$((failures + 1))
    fi
}

mkdir -p "$bin" "$csgo" "$app" "$demos" "$steamapps/common/SteamLinuxRuntime_sniper" \
    "$HOME/.local/share/Steam/config" "$box/bin"
printf '"GameInfo"\n{\n\tSearchPaths\n\t{\n\t\tGame\tcsgo\n\t}\n}\n' > "$csgo/gameinfo.gi"
cp "$csgo/gameinfo.gi" "$box/gameinfo.before"
printf 'PatchVersion=1.42.0.2\n' > "$csgo/steam.inf"
printf '"users"\n{\n"76561197960265772" { "MostRecent" "1" }\n}\n' > "$HOME/.local/share/Steam/config/loginusers.vdf"
printf 'PBDEMS2\0rest' > "$demos/partida é.dem"
cp "$built/cs-demo-ui" "$built/libserver.so" "$built/libcs_demo_ui_vulkan_layer.so" linux/cs_demo_ui_layer.json.in "$app/"
cat > "$steamapps/common/SteamLinuxRuntime_sniper/_v2-entry-point" <<'X'
#!/bin/bash
[ "$1" = --verb=waitforexitandrun ] && [ "$2" = -- ] || exit 64
shift 2
"$@"
X
printf '#!/bin/bash\ncd "$(dirname "$0")/bin/linuxsteamrt64"\nexec "$PWD/cs2" "$@"\n' > "$root/game/cs2.sh"
cat > "$box/cs2.c" <<'X'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int argc, char** argv) {
    FILE* seen = fopen(getenv("SEEN"), "w");
    for (int i = 1; i < argc; i++) fprintf(seen, "%s%s", i > 1 ? "|" : "", argv[i]);
    fprintf(seen, "\n%s\n%s\n%s\n%s\n", getenv("HUD_FOLLOW_PLAYER"), getenv("VK_ADD_IMPLICIT_LAYER_PATH"),
            getenv("PRESSURE_VESSEL_FILESYSTEMS_RW"), getenv("HUD_HISTORY_FILE"));
    for (int i = 1; i + 1 < argc; i++)
        if (strcmp(argv[i], "+playdemo") == 0) {
            char magic[8] = "";
            FILE* demo = fopen(argv[i + 1], "rb");
            if (demo) fread(magic, 1, 7, demo);
            fprintf(seen, "%s\n", magic);
        }
    fclose(seen);
    system("grep -c cs-demo-ui ../../csgo/gameinfo.gi >> \"$SEEN\"; "
           "ls ../../csgo/cs_demo_ui/bin/linuxsteamrt64 ../../csgo/cs_demo_ui/vulkan >> \"$SEEN\"");
    FILE* log = fopen("csdm.log", "w");
    fprintf(log, "First hooked frame\n");
    fclose(log);
    sleep(atoi(getenv("PLAY_SECONDS")));
    return 0;
}
X
gcc -w -o "$bin/cs2" "$box/cs2.c"
chmod +x "$root/game/cs2.sh" "$steamapps/common/SteamLinuxRuntime_sniper/_v2-entry-point"
cat > "$app/hud-history" <<'X'
#!/bin/bash
[ "$3" = -repair-to ] && exit 3
sleep 1
echo history > "$4"
X
chmod +x "$app/hud-history"
export SEEN=$box/seen PLAY_SECONDS=3
play() { timeout 60 "$app/cs-demo-ui" "$demos/partida é.dem" "$@"; }

steam=
# The launcher looks for Steam among all processes, so this check needs Steam closed.
if pgrep -x steam >/dev/null; then
    echo "skip refuses without Steam: Steam is open"
else
    play > "$box/out" 2>&1
    check "refuses without Steam" "$?/$(grep -c "Steam isn't running" "$box/out")" 1/1
fi
cp "$(command -v sleep)" "$box/bin/steam"
"$box/bin/steam" 600 &
steam=$!
sleep 0.3

play -- -sw -width 1280 > "$box/out" 2>&1
check "a session ends well" $? 0
check "the launch options" "$(sed -n 1p "$SEEN")" \
    "-insecure|-novid|+cl_demo_predict|2|+playdemo|$data/playable/partida __.dem|-sw|-width|1280"
check "follows the Steam account" "$(sed -n 2p "$SEEN")" 76561197960265772
check "the layer's folder" "$(sed -n 3p "$SEEN")" "$csgo/cs_demo_ui/vulkan/implicit_layer.d"
check "shares the demo's disk with the container" "$(sed -n 4p "$SEEN")" "$demos"
check "a demo with accents plays through a link" "$(sed -n 6p "$SEEN")" PBDEMS2
check "gameinfo.gi has one line meanwhile" "$(sed -n 7p "$SEEN")" 1
check "the plugin and the layer are there" "$(grep -cE '^lib(server|cs_demo_ui_vulkan_layer)\.so$' "$SEEN")" 2
check "says the HUD runs" "$(grep -c 'The HUD is running in CS2' "$box/out")" 1
check "says the demo is read" "$(grep -c 'Read the whole demo in' "$box/out")" 1
check "gameinfo.gi is as before" "$(cmp "$csgo/gameinfo.gi" "$box/gameinfo.before" && echo same)" same
check "nothing is left in the game" "$(ls "$csgo" | tr '\n' ' ')" "gameinfo.gi steam.inf "
check "nor the link" "$(ls "$data/playable")" ""

# For cs-demo-ui-window: --events tags every line, and stdin takes stop.
play --events > "$box/out" 2>&1
check "--events: a session ends well" $? 0
check "--events: every line is tagged" "$(grep -cv $'\t' "$box/out")" 0
check "--events: the session's steps" \
    "$(for kind in installed running hud closed clean; do grep -c "^$kind"$'\t' "$box/out"; done | tr '\n' ' ')" \
    "1 1 1 1 1 "
check "--events: the whole demo" "$(grep -cE '^history-(reading|ready)'$'\t' "$box/out")" 1
# A CS2 left open: --wait waits for it, and stop ends the wait.
open_cs2() { (cd "$bin" && PLAY_SECONDS=$1 SEEN=$box/seen-open exec "$bin/cs2") > /dev/null 2>&1 & }
open_cs2 2
sleep 0.5
play --events --wait > "$box/out" 2>&1
check "--wait waits for CS2 to close" "$?/$(grep -c '^wait'$'\t' "$box/out")/$(grep -c '^running' "$box/out")" 0/1/1
open_cs2 30
open=$!
sleep 0.5
(sleep 1; echo stop) | play --events --wait > "$box/out" 2>&1
check "stop ends the wait" "$?/$(grep -c 'Stopped before CS2 started' "$box/out")" 1/1
kill -KILL $open
wait $open 2>/dev/null
sleep 0.3

# Ctrl+C closes the game and still cleans up.
PLAY_SECONDS=50 play > "$box/out" 2>&1 &
session=$!
sleep 3
play > "$box/out2" 2>&1
check "a second start is refused" "$?/$(grep -c 'already playing a demo' "$box/out2")" 1/1
pkill -INT -f "^$app/cs-demo-ui"
wait $session
check "stops on Ctrl+C" "$(grep -c 'Closing CS2' "$box/out")/$(pgrep -fc "^$bin/cs2")" 1/0
check "and cleans up" "$(cmp "$csgo/gameinfo.gi" "$box/gameinfo.before" && ls "$csgo" | wc -l)" 2

# Killed outright: the next start cleans up.
PLAY_SECONDS=50 play > "$box/out" 2>&1 &
sleep 3
pkill -KILL -f "^$app/cs-demo-ui"
"$app/cs-demo-ui" --restore > "$box/out2" 2>&1
check "refuses to clean up under a running CS2" "$?/$(grep -c 'already open' "$box/out2")" 1/1
pkill -KILL -f "^$bin/cs2"
sleep 0.3
"$app/cs-demo-ui" --restore > "$box/out2" 2>&1
check "--restore after a crash" "$?/$(cmp "$csgo/gameinfo.gi" "$box/gameinfo.before" && ls "$csgo" | wc -l)" 0/2

# The window, when it's built: a session from start to end with no screen, on SDL's offscreen driver. It writes what
# it drew to HUD_DEV_WINDOW_DUMP, phase in the first line, and its last frame to out/linux-check-window.bmp.
if [ -x "$built/cs-demo-ui-window" ]; then
    cp "$built/cs-demo-ui-window" "$app/"
    dump=$box/window-dump.txt
    window() {
        # A demo opens on its players first; AUTOPLAY presses Play once they're read.
        SDL_VIDEO_DRIVER=offscreen HUD_DEV_WINDOW_DUMP=$dump HUD_DEV_WINDOW_PICTURE=$PWD/out/linux-check-window.bmp \
            HUD_DEV_WINDOW_AUTOPLAY=1 timeout 60 "$app/cs-demo-ui-window" "$@"
    }
    phase() { head -1 "$dump" 2>/dev/null | cut -f4; }
    PLAY_SECONDS=3 window "$demos/partida é.dem" > "$box/window-out" 2>&1 &
    shown=$!
    for _ in $(seq 100); do [ "$(phase)" = busy ] && break; sleep 0.1; done
    window "$demos/partida é.dem" > /dev/null 2>&1
    check "a second window hands its demo to the first" "$?/$(pgrep -fc "^$app/cs-demo-ui-window")" 0/1
    for _ in $(seq 150); do [ "$(phase)" = done ] && break; sleep 0.1; done
    check "the window plays a demo to the end" \
        "$(phase)/$(grep -c $'^row-done\t.*CS2 is back to normal' "$dump")" done/1
    check "and keeps the second demo for later" "$(grep -c 'One demo at a time' "$dump")" 1
    check "the game is clean after the window's session" \
        "$(cmp "$csgo/gameinfo.gi" "$box/gameinfo.before" && ls "$csgo" | wc -l)" 2
    pkill -TERM -f "^$app/cs-demo-ui-window"
    wait $shown
    check "the window closes on SIGTERM" $? 0
fi

# linux/install.sh: --uninstall takes everything away, also with no CS2 installed, but not while CS2 is open.
# What install.sh adds; the data folder (progress.csv, recent demos) stays.
installed() {
    ls -d "$1/.local/share/cs-demo-ui/app" "$1"/.local/bin/cs-demo-ui* "$1/.local/share/applications/cs-demo-ui.desktop" \
        "$1/.local/share/mime/packages/cs-demo-ui.xml" 2>/dev/null | wc -l
}
# A release's install.sh installs the files beside it, a checkout's those in out/linux.
installer=linux/install.sh
[ ! -e "$built/install.sh" ] || installer=$built/install.sh
nocs2=$box/no-cs2
mkdir -p "$nocs2"
HOME=$nocs2 "$app/cs-demo-ui" --restore > "$box/out" 2>&1
check "--restore with no CS2 has nothing to remove" "$?/$(grep -c 'Nothing to remove' "$box/out")" 0/1
HOME=$nocs2 XDG_DATA_HOME= "$installer" > /dev/null 2>&1
HOME=$nocs2 XDG_DATA_HOME= "$installer" --uninstall > "$box/out" 2>&1
check "--uninstall with no CS2 leaves nothing" "$?/$(installed "$nocs2")" 0/0
XDG_DATA_HOME= "$installer" > /dev/null 2>&1
open_cs2 30
open=$!
sleep 0.5
XDG_DATA_HOME= "$installer" --uninstall > "$box/out" 2>&1
check "--uninstall waits for CS2 to close" "$?/$(grep -c 'Not removed' "$box/out")/$([ -x "$data/app/cs-demo-ui" ] && echo kept)" \
    1/1/kept
kill -KILL $open
wait $open 2>/dev/null
sleep 0.3
XDG_DATA_HOME= "$installer" --uninstall > "$box/out" 2>&1
check "then takes everything away" "$?/$(installed "$HOME")/$(ls "$csgo" | wc -l)" 0/0/2

[ $failures = 0 ] && echo "All checks passed." || echo "$failures checks failed."
exit $((failures > 0))
