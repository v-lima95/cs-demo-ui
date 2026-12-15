#!/usr/bin/env bash
# Installs the build in out/linux for this user, with a menu entry that opens .dem files. No root needed.
#
#   linux/install.sh              install, or replace an older one
#   linux/install.sh --uninstall  remove it (recordings, settings and progress.csv stay)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
share=${XDG_DATA_HOME:-$HOME/.local/share}
app=$share/cs-demo-ui/app
bin=$HOME/.local/bin
entry=$share/applications/cs-demo-ui.desktop
mime=$share/mime/packages/cs-demo-ui.xml

refresh() {
    ! command -v update-mime-database >/dev/null || update-mime-database "$share/mime" >/dev/null 2>&1 || true
    ! command -v update-desktop-database >/dev/null || update-desktop-database "$share/applications" 2>/dev/null || true
}

if [ "${1:-}" = --uninstall ]; then
    # Not while the HUD may still be in CS2: nothing would be left to take it out.
    if [ -x "$app/cs-demo-ui" ] && ! "$app/cs-demo-ui" --restore; then
        echo "Not removed: the HUD may still be in CS2. Fix what's said above, then run this again." >&2
        exit 1
    fi
    rm -rf "$app"
    rm -f "$bin/cs-demo-ui" "$bin/cs-demo-ui-window" "$entry" "$mime"
    refresh
    echo "Removed."
    exit 0
fi

# From a release archive the files are beside this script, from a checkout in out/linux.
files=$here
[ -e "$files/libserver.so" ] || files=$here/../out/linux
if [ ! -e "$files/libserver.so" ] || [ ! -e "$files/cs-demo-ui" ]; then
    echo "Nothing to install: run linux/build.sh first." >&2
    exit 1
fi
mkdir -p "$app" "$bin" "$share/applications" "$share/mime/packages"
for name in cs-demo-ui cs-demo-ui-window libserver.so libcs_demo_ui_vulkan_layer.so cs_demo_ui_layer.json.in \
    hud-history; do
    rm -f "$app/$name"
    [ ! -e "$files/$name" ] || cp "$files/$name" "$app/$name"
done
chmod +x "$app/cs-demo-ui"
[ ! -e "$app/hud-history" ] || chmod +x "$app/hud-history"
ln -sf "$app/cs-demo-ui" "$bin/cs-demo-ui"
# The menu entry opens the window, or without one (no SDL3 at build time) the launcher in a terminal.
if [ -e "$app/cs-demo-ui-window" ]; then
    chmod +x "$app/cs-demo-ui-window"
    ln -sf "$app/cs-demo-ui-window" "$bin/cs-demo-ui-window"
    exec_line="\"$app/cs-demo-ui-window\" %F"
    terminal=false
else
    rm -f "$bin/cs-demo-ui-window"
    exec_line="\"$app/cs-demo-ui\" --pause %f"
    terminal=true
fi
cat > "$entry" <<EOF
[Desktop Entry]
Type=Application
Name=cs-demo-ui
Comment=Play a CS2 demo with the counter-strafe panel
Exec=$exec_line
Terminal=$terminal
Icon=applications-games
Categories=Game;
MimeType=application/x-cs2-demo;
StartupWMClass=cs-demo-ui
EOF
cat > "$mime" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-cs2-demo">
    <comment>CS2 demo</comment>
    <magic><match type="string" offset="0" value="PBDEMS2"/></magic>
    <glob pattern="*.dem"/>
  </mime-type>
</mime-info>
EOF
refresh
if [ -e "$app/cs-demo-ui-window" ]; then
    echo "Installed. Open cs-demo-ui from the menu, open a .dem file with it, or run cs-demo-ui match.dem."
else
    echo "Installed. Run cs-demo-ui match.dem, or open a .dem file with cs-demo-ui."
fi
case ":$PATH:" in
    *":$bin:"*) ;;
    *) echo "$bin isn't in your PATH: use $bin/cs-demo-ui, or the menu entry." ;;
esac
