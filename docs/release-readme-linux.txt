cs-demo-ui {VERSION} for Linux
In-game HUD for CS2 demos: the watched player's speed against their weapon's
accuracy limit, whether each shot was at accurate speed, and their keys.
For the native Linux CS2, on Vulkan.

INSTALLING

    ./install.sh

It installs for your user only, no root: a menu entry that opens .dem files,
and the cs-demo-ui command. ./install.sh --uninstall removes it; recordings,
settings and progress.csv stay.

WATCHING A DEMO

1. Start Steam.
2. Open cs-demo-ui from the menu and drop a .dem file on its window, or open
   a .dem file with it. When the game closes, it removes the HUD.

The HUD needs the game's -insecure mode, which turns VAC off while you watch;
cs-demo-ui starts the game that way. Start the game from Steam as usual before
playing on VAC servers again.

If CS2 crashes, the HUD is removed at the next start, or with "Remove the
HUD from CS2" in the window's menu, or cs-demo-ui --restore.

From a terminal: cs-demo-ui match.dem. Every option: cs-demo-ui --help
Linux guide: https://github.com/{REPO}/blob/main/docs/linux.md

CHECKING YOUR DOWNLOAD

SHA256SUMS.txt on the release page lists the SHA-256 of every file there.

This tool never asks you to run it as root or log in to Steam. None of its
files makes network connections.

Licences: THIRD-PARTY-NOTICES.md, and SDL3-LICENSE.txt for SDL3, which is
inside cs-demo-ui-window.
Source: https://github.com/{REPO}
