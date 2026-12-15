#!/usr/bin/env bash
# Builds the Linux release, dist/cs-demo-ui-linux-x64.tar.gz, in CS2's own Steam Runtime (sniper) SDK: the plugin
# and layer load in that runtime, and the programs run on any distribution with glibc 2.31 or newer and need no
# SDL3 installed. Needs Docker, Go and curl. release.yml runs it; it works the same on a PC.
#
#   linux/package.sh <version> [output folder]
set -euo pipefail
version=${1:?usage: linux/package.sh <version> [output folder]}
cd "$(dirname "$0")/.."
root=$PWD
dist=$(realpath -m "${2:-$root/dist}")
out=$root/out/linux-release
obj=$root/out/obj/linux-release
pin() { sed -n "s/^$1 *= *//p" tools/pins.txt; }
image=$(pin sniper_sdk)
name=cs-demo-ui-$version-linux-x64

if [ ! -e plugin/cs2-server-plugin/deps/s2sdk/public ] || [ ! -e plugin/cs2-server-plugin/deps/imgui/imgui.h ]; then
    git submodule update --init --depth 1 -- plugin
fi
rm -rf "$out" "$obj"
mkdir -p "$out" "$dist"

tools/history/build.sh "$out/hud-history"

# SDL3 from source, statically linked and with every system library it can use (X11, Wayland, D-Bus...) opened
# when the window starts: the runtime's own SDL3 needs libdecor and others a desktop may lack. Video only.
sdl=$(pin sdl3)
sdl_archive=$root/out/cache/SDL3-$sdl.tar.gz
if ! echo "$(pin sdl3_sha256)  $sdl_archive" | sha256sum -c --quiet - 2>/dev/null; then
    mkdir -p "$root/out/cache"
    curl -fsSL --retry 3 -o "$sdl_archive" "https://github.com/libsdl-org/SDL/releases/download/release-$sdl/SDL3-$sdl.tar.gz"
    echo "$(pin sdl3_sha256)  $sdl_archive" | sha256sum -c --quiet -
fi
mkdir -p "$obj/sdl3"
tar -xzf "$sdl_archive" -C "$obj/sdl3" --strip-components=1

# --user keeps the build's files the caller's.
docker run --rm --user "$(id -u):$(id -g)" -v "$root:/src" -w /src -e HOME=/tmp "$image" bash -euo pipefail -c '
    out=/src/out/linux-release obj=/src/out/obj/linux-release
    cmake -S $obj/sdl3 -B $obj/sdl3/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$obj/sdl3/prefix \
        -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_DEPS_SHARED=ON -DSDL_AUDIO=OFF \
        -DSDL_CAMERA=OFF -DSDL_JOYSTICK=OFF -DSDL_HAPTIC=OFF -DSDL_HIDAPI=OFF -DSDL_SENSOR=OFF -DSDL_POWER=OFF >/dev/null
    cmake --build $obj/sdl3/build -j"$(nproc)" >/dev/null
    cmake --install $obj/sdl3/build >/dev/null
    make -C plugin/cs2-server-plugin -f hud.mk -j"$(nproc)" OUT=$out OBJ=$obj hud
    make -C linux -j"$(nproc)" OUT=$out OBJ=$obj VERSION="$1" LDFLAGS="-pthread -static-libstdc++ -static-libgcc" \
        SDL_CFLAGS="-I$obj/sdl3/prefix/include" SDL_LIBS="$obj/sdl3/prefix/lib/libSDL3.a -ldl -lm -lrt" launcher window
' build "$version"
cp "$obj/sdl3/LICENSE.txt" "$out/SDL3-LICENSE.txt"
cp linux/cs_demo_ui_layer.json.in linux/install.sh LICENSE THIRD-PARTY-NOTICES.md "$out/"
sed "s|{VERSION}|$version|; s|{REPO}|${GITHUB_REPOSITORY:-v-lima95/cs-demo-ui-linux}|" docs/release-readme-linux.txt > "$out/README.txt"

# The window must start where SDL3 isn't installed, and nothing may need a newer glibc than CS2's runtime has.
if objdump -p "$out/cs-demo-ui-window" | grep -E 'NEEDED +lib(SDL|stdc\+\+)'; then
    echo "cs-demo-ui-window needs a library the release doesn't bring" >&2
    exit 1
fi
for file in cs-demo-ui cs-demo-ui-window libserver.so libcs_demo_ui_vulkan_layer.so; do
    newest=$(objdump -T "$out/$file" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
    if [ "$(printf '%s\nGLIBC_2.31\n' "$newest" | sort -V | tail -1)" != GLIBC_2.31 ]; then
        echo "$file needs $newest, newer than the runtime's 2.31" >&2
        exit 1
    fi
done

# The same files give the same archive: fixed order, times and owners.
epoch=$(git log -1 --format=%ct HEAD)
(cd "$out" && tar --sort=name --mtime="@$epoch" --owner=0 --group=0 --numeric-owner --mode=u+w,go-w \
    --transform="s|^|$name/|" -cf - -- *) | gzip -9n > "$dist/cs-demo-ui-linux-x64.tar.gz"
(cd "$out" && sha256sum cs-demo-ui cs-demo-ui-window libserver.so libcs_demo_ui_vulkan_layer.so hud-history)
(cd "$dist" && sha256sum cs-demo-ui-linux-x64.tar.gz)
