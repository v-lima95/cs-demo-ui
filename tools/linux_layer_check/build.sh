#!/usr/bin/env bash
# Builds and runs layer_check, after linux/build.sh. Needs a Vulkan driver with VK_EXT_headless_surface: Mesa's
# lavapipe (no GPU needed) or RADV. Pictures go to out/linux-check. The layer of linux/package.sh's build:
# tools/linux_layer_check/build.sh out/linux-release
set -euo pipefail
cd "$(dirname "$0")/../.."
built=${1:-out/linux}
plugin=plugin/cs2-server-plugin
objects=out/obj/linux/plugin
out=$PWD/out/linux-check
game=$out/game
headers=${VULKAN_HEADERS:+-I$VULKAN_HEADERS}
rm -rf "$out"
mkdir -p "$game/csgo/cs_demo_ui/vulkan/implicit_layer.d" "$out/lib"

g++ -std=c++17 -shared -fPIC -I$plugin -o "$out/lib/libSDL3.so.0" tools/linux_layer_check/fake_sdl.cpp
hud=()
for name in overlay_linux hud_buttons_overlay_linux hud_overlay hud_panel hud_credit hud_panel_model \
    hud_speed_history hud_panel_layout hud_playback hud_settings hud_recovery hud_game_shot hud_shots hud_weapon \
    hud_velocity hud_fonts_linux; do
    hud+=("$objects/$name.o")
done
s2=$plugin/deps/s2sdk
# shellcheck disable=SC2086
g++ -std=c++17 -O1 -g -w -DPOSIX=1 -DCOMPILER_GCC=1 -DPLATFORM_POSIX=1 -DX64BITS=1 -DPLATFORM_64BITS=1 -DLINUX=1 \
    -Dstricmp=strcasecmp -D_GLIBCXX_USE_CXX11_ABI=0 -DHUD_MINIMAL=1 -DIMGUI_USE_WCHAR32 -DNDEBUG \
    -I$plugin -I$plugin/deps/imgui -Ishared -I$plugin/deps/json/include -I$plugin/protobuf \
    -I$s2/public -I$s2/public/tier0 -I$s2/public/tier1 -I$s2/public/mathlib -I$s2/game/shared \
    -I$s2/thirdparty/protobuf-3.21.8/src $headers \
    -o "$out/layer_check" tools/linux_layer_check/layer_check.cpp "${hud[@]}" $objects/deps/imgui/*.o \
    ${VULKAN_LIB:--lvulkan} -ldl -lpthread

cp "$built/libcs_demo_ui_vulkan_layer.so" "$game/csgo/cs_demo_ui/vulkan/"
sed "s|@LIBRARY@|$game/csgo/cs_demo_ui/vulkan/libcs_demo_ui_vulkan_layer.so|" linux/cs_demo_ui_layer.json.in \
    > "$game/csgo/cs_demo_ui/vulkan/implicit_layer.d/cs_demo_ui_overlay.json"
# The check clicks every button, the credit's link too: no browser.
printf '#!/bin/sh\necho "$@" >> "%s/opened-links.txt"\n' "$out" > "$out/lib/xdg-open"
chmod +x "$out/lib/xdg-open"
cd "$out"
PATH=$out/lib:$PATH VK_ADD_IMPLICIT_LAYER_PATH=$game/csgo/cs_demo_ui/vulkan/implicit_layer.d XDG_DATA_DIRS=$game/csgo/cs_demo_ui:${XDG_DATA_DIRS:-/usr/local/share:/usr/share} \
    ENABLE_CS_DEMO_UI_OVERLAY=1 LD_LIBRARY_PATH=$out/lib ./layer_check "$game" "$out"
