#!/usr/bin/env bash
# The launcher from start to end on a made-up Steam: a stand-in for the Steam runtime and for CS2, which checks what it
# was given. After linux/build.sh: tests/linux/launcher_check.sh
set -uo pipefail
cd "$(dirname "$0")/../.."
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
printf 'PatchVersion=1.42.0.1\n' > "$csgo/steam.inf"
printf '"users"\n{\n"76561197960265772" { "MostRecent" "1" }\n}\n' > "$HOME/.local/share/Steam/config/loginusers.vdf"
printf 'PBDEMS2\0rest' > "$demos/partida é.dem"
cp out/linux/cs-demo-ui out/linux/libserver.so out/linux/libcs_demo_ui_vulkan_layer.so linux/cs_demo_ui_layer.json.in \
    "$app/"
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
check "says the demo is read" "$(grep -c 'The whole demo is read' "$box/out")" 1
check "gameinfo.gi is as before" "$(cmp "$csgo/gameinfo.gi" "$box/gameinfo.before" && echo same)" same
check "nothing is left in the game" "$(ls "$csgo" | tr '\n' ' ')" "gameinfo.gi steam.inf "
check "nor the link" "$(ls "$data/playable")" ""

# Ctrl+C closes the game and still cleans up.
PLAY_SECONDS=50 play > "$box/out" 2>&1 &
sleep 3
play > "$box/out2" 2>&1
check "a second start is refused" "$?/$(grep -c 'already running' "$box/out2")" 1/1
pkill -INT -f "^$app/cs-demo-ui"
wait %2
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

[ $failures = 0 ] && echo "All checks passed." || echo "$failures checks failed."
exit $((failures > 0))
