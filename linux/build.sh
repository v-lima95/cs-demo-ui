#!/usr/bin/env bash
# Builds cs-demo-ui for Linux into out/linux. See docs/linux.md.
#
#   linux/build.sh            plugin, Vulkan layer, history reader, launcher, window
#   linux/build.sh --test     also runs the unit tests
set -euo pipefail
cd "$(dirname "$0")/.."
out=$PWD/out/linux

missing=()
for tool in git make g++ python3; do
    command -v "$tool" >/dev/null || missing+=("$tool")
done
if [ ${#missing[@]} -gt 0 ]; then
    echo "Missing: ${missing[*]} (Arch, CachyOS: sudo pacman -S --needed base-devel git python vulkan-headers go sdl3)" >&2
    exit 1
fi
if [ -z "${VULKAN_HEADERS:-}" ] && ! echo '#include <vulkan/vk_layer.h>' | g++ -x c++ -fsyntax-only - 2>/dev/null; then
    echo "The Vulkan headers are missing: vulkan-headers on Arch and CachyOS, libvulkan-dev on Debian and Ubuntu," >&2
    echo "vulkan-headers on Fedora. Or set VULKAN_HEADERS to the include folder of a Vulkan-Headers checkout." >&2
    exit 1
fi

# Not csgo-plugin's SDK: it's large, and the CS:GO plugin is for Windows only.
if [ ! -e plugin/cs2-server-plugin/deps/s2sdk/public ] || [ ! -e plugin/cs2-server-plugin/deps/imgui/imgui.h ] ||
    [ ! -e tests/deps/doctest/doctest ]; then
    git submodule update --init --depth 1 -- plugin tests
fi

mkdir -p "$out"
make -C plugin/cs2-server-plugin -f hud.mk -j"$(nproc)" VULKAN_HEADERS="${VULKAN_HEADERS:-}" hud
make -C linux -j"$(nproc)" launcher
if pkg-config --exists sdl3 2>/dev/null; then
    make -C linux -j"$(nproc)" window
else
    rm -f "$out/cs-demo-ui-window"
    echo "SDL3 isn't installed, so the window isn't built: cs-demo-ui works from a terminal. Install sdl3 (Arch," >&2
    echo "CachyOS) or libsdl3-dev (Debian, Ubuntu) and run this again to get it." >&2
fi
cp linux/cs_demo_ui_layer.json.in "$out/"

if command -v go >/dev/null; then
    tools/history/build.sh "$out/hud-history" ||
        echo "The history reader didn't build: the HUD works without steps, summary and a graph after seeks." >&2
else
    echo "Go isn't installed, so hud-history isn't built: the HUD works without steps, summary and a graph after" >&2
    echo "seeks. Install go and run this again to get them." >&2
fi

if [ "${1:-}" = --test ]; then
    make -C linux -j"$(nproc)" test
fi
if [ -e "$out/cs-demo-ui-window" ]; then
    echo "Built in $out. Open the window: $out/cs-demo-ui-window, or play a demo: $out/cs-demo-ui match.dem"
else
    echo "Built in $out. Play a demo: $out/cs-demo-ui match.dem"
fi
