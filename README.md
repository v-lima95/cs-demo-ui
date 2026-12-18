# cs-demo-ui for Linux

See whether your shots were accurate. cs-demo-ui adds a panel to CS2 demos that shows, for the player you're watching, how fast they're moving, whether they were slow enough to shoot accurately, and how well each shot was timed against their counter-strafe.

![CS2 playing a demo, with the cs-demo-ui panel at the right edge of the screen](docs/images/how-to-use/demo-with-panel.jpg)

For the native Linux CS2. It started as a fork of [kauffinger/cs-demo-ui](https://github.com/kauffinger/cs-demo-ui), but is now Linux only, with the panel drawn through Vulkan, CS2 demos only, and its own additions such as picking the player from the demo's list and the full match stats after a demo. **On Windows, use the original:** [kauffinger/cs-demo-ui releases](https://github.com/kauffinger/cs-demo-ui/releases/latest).

Free and open source. **[Download for Linux](https://github.com/v-lima95/cs-demo-ui-linux/releases/latest)** · **[Linux guide](docs/linux.md)** · **[Full guide with screenshots](docs/how-to-use.md)**

## What you need

- A Linux PC with CS2 installed through Steam (the native version, not Proton), and glibc 2.31 or newer: Ubuntu 20.04, Debian 11, Fedora 32 and later.
- Steam running and signed in.
- A demo: a `.dem` file from your CS2 match history, FACEIT, HLTV or anywhere else. If it came packed (`.zip`, `.rar`, `.gz`…), unpack it first.

## Install

The release brings its own libraries. It needs only two things from the system.

**glibc 2.31 or newer.** glibc is the system's C library: it comes with the distribution and can't be installed or updated on its own. Check it in a terminal:

```bash
ldd --version
```

The first line ends with the version, e.g. `ldd (GNU libc) 2.39`. Ubuntu 20.04, Debian 11, Fedora 32, openSUSE Leap 15.3 and later have 2.31 or newer, and Arch-based distributions always do. If yours is older, upgrade the distribution.

**curl**, to download the release. Most distributions have it; if `curl --version` says the command isn't found:

```bash
sudo apt install curl        # Debian, Ubuntu, Linux Mint, Pop!_OS
sudo dnf install curl        # Fedora
sudo pacman -S curl          # Arch, CachyOS, Manjaro
sudo zypper install curl     # openSUSE
```

Then, in a terminal:

```bash
url=$(curl -fsSL https://api.github.com/repos/v-lima95/cs-demo-ui-linux/releases/latest | grep -o 'https://[^"]*-linux-x64\.tar\.gz' | head -n 1)
curl -LO "$url"
tar -xzf "${url##*/}"
cd "$(basename "$url" .tar.gz)"
./install.sh
```

1. The first line asks GitHub for the latest release's download link, `cs-demo-ui-<version>-linux-x64.tar.gz`. `curl -LO` downloads it into the current folder.
2. `tar -xzf` extracts it into a folder named `cs-demo-ui-<version>-linux-x64`.
3. `cd` goes into that folder.
4. `./install.sh` copies the program to `~/.local/share/cs-demo-ui/app`, adds **cs-demo-ui** to the applications menu, makes it open `.dem` files, and adds the `cs-demo-ui` command to `~/.local/bin`. It installs for your user only, so no `sudo`.

To update, do the same with the new release. To remove it, run `./install.sh --uninstall` in the release's folder (any release's works). Recordings, settings and `progress.csv` stay.

## Watch a demo

1. Start Steam.
2. Open **cs-demo-ui** from the applications menu and drop your `.dem` file on its window, or click **Open demo…**. Opening a `.dem` file with cs-demo-ui from the file manager works too, and so does `cs-demo-ui match.dem` in a terminal.

3. The window reads the demo (about 10 seconds) and, before CS2 starts, shows its map and players with their kills, deaths and assists. Click the player you want to watch. If you played in the demo, you're already picked.

   <img src="docs/images/how-to-use/window-players.png" width="480" alt="The window listing the players of FURIA vs Spirit on Dust II in two teams, with kills, deaths and assists. donk is picked.">

4. Click **Play**. CS2 starts the demo with the panel and the camera on that player.
5. Close CS2 when you're done. The window removes the panel and shows how that player did: first shots, match and shooting.

   <img src="docs/images/how-to-use/window-done.png" width="480" alt="The window after CS2 closed: 75%, 83 of donk's 111 first shots accurate, one thing to practise, and donk's match and shooting stats">

Closing the window while CS2 runs only minimizes it.

**VAC is off while you watch.** CS2 loads the panel only in `-insecure` mode, so that's how cs-demo-ui starts it. In that mode you can't join VAC-secured servers: to play, close CS2 and start it from Steam.

Use CS2's own demo controls to pause, change speed and switch players.

## Read the panel

The large word says what the player can do right now:

- **ACCURATE** (green): slow enough that moving doesn't hurt their aim.
- **MOVING** (amber, red near full speed): too fast to shoot accurately.
- **IN AIR** (red): jumping or falling.

Below it: their speed, how far it is from the weapon's limit, and a graph of the last 2 seconds with every shot marked (a dot for an accurate shot, a cross for a moving one) and the keys they held.

Click **INFO** under the graph to see how the last shot was timed: "stopped 31 ms before" means they fired 31 ms after getting slow enough; "94 ms too early" means they fired 94 ms before.

| Mid-strafe | Shot fired too early | Clean counter-strafe |
|---|---|---|
| ![Panel showing MOVING at 196 u/s, 119 over the limit](docs/images/how-to-use/panel-moving.png) | ![Panel showing the last shot as MOVING, 94 ms too early](docs/images/how-to-use/panel-too-early.png) | ![Panel showing the last shot as ACCURATE, stopped 31 ms before](docs/images/how-to-use/panel-accurate.png) |
| Fired while still moving. | Got slow enough 94 ms after the shot. | Fired 31 ms after stopping. Moving again now; the bottom row keeps the shot's result. |

The [guide](docs/how-to-use.md#read-the-panel) explains every part.

## More you can do

Move the mouse cursor over the panel (e.g. with CS2's demo controls open) to see its buttons.

- **Replay a moment:** jump back or forward 2, 5 or 10 seconds, or step one tick at a time.
- **Step through duels:** each kill and death of the player you're watching, from 5 seconds before it. The control panel (the button left of ≡) steps through their kills, deaths and bad shots too.
- **Compare players:** after a demo, **Watch other player** goes back to its player list.
- **Get a summary:** when CS2 closes, the window sums up the player's first shots, match and shooting by weapon and, if it sees a pattern, names one habit to practise.
- **Arrange it:** drag the panel anywhere, stretch the graph up to 10 seconds, turn off any part you don't need.

How to use each of these: [the guide](docs/how-to-use.md).

## Build it yourself

First the tools to build it, by distribution:

```bash
# Arch, CachyOS, Manjaro
sudo pacman -S --needed base-devel git python vulkan-headers go sdl3
# Debian 13, Ubuntu 25.04 or newer
sudo apt install build-essential git python3 libvulkan-dev golang libsdl3-dev pkg-config
# Fedora
sudo dnf install gcc-c++ make git python3 vulkan-headers golang SDL3-devel pkgconf-pkg-config
# openSUSE Tumbleweed
sudo zypper install gcc-c++ make git python3 vulkan-headers go SDL3-devel pkgconf-pkg-config
```

What each is for:

| Package | For |
|---|---|
| `base-devel`, `build-essential`, `gcc-c++`, `make` | The C++ compiler and `make`, which build the plugin, the Vulkan layer, the launcher and the window |
| `git` | Downloading the code and its submodules (CS Demo Manager's plugin, Dear ImGui, the Source 2 SDK) |
| `python`, `python3` | A step of the `hud-history` build |
| `vulkan-headers`, `libvulkan-dev` | The Vulkan definitions the layer that draws the panel is built against |
| `go`, `golang` | `hud-history`, which reads the whole demo for kill, death and bad-shot steps, the summary, and the graph after a seek. It fetches the Go version it needs by itself |
| `sdl3`, `libsdl3-dev`, `SDL3-devel` | The window |
| `pkg-config`, `pkgconf-pkg-config` | Finding SDL3 |

Ubuntu 24.04 and older Debian have no SDL3 package: the build then has no window, only the `cs-demo-ui` command. Use the release there.

Then:

```bash
git clone https://github.com/v-lima95/cs-demo-ui-linux.git
cd cs-demo-ui-linux
linux/build.sh --test
linux/install.sh
```

1. `git clone` downloads the code into a `cs-demo-ui-linux` folder, and `cd` goes into it.
2. `linux/build.sh` builds everything into `out/linux`, fetching the submodules the first time. `--test` also runs the unit tests; leave it out to build faster.
3. `linux/install.sh` installs that build, as `./install.sh` does in [Install](#install). `linux/install.sh --uninstall` removes it.

To update: `git pull`, then `linux/build.sh` and `linux/install.sh` again.

The terminal launcher, logs when no panel shows, and how it works on Linux: [docs/linux.md](docs/linux.md).

## If something goes wrong

The window says what's wrong:

| It says | What to do |
|---|---|
| Steam isn't running | Start Steam. The window carries on by itself. |
| CS2 is already open | Close CS2: cs-demo-ui has to start it. |
| already playing a demo | Close the game that cs-demo-ui started, then open the next demo. |
| CS Demo Manager's plugin is still in CS2 | Close CS2 from CS Demo Manager so it removes its plugin, then try again. |

- **No panel:** the panel shows only while the camera is on a player. Otherwise check that `csdm_buttons_overlay` isn't `false` in `game/csgo/cfg/csdm_settings.json`, then the logs: [If no panel shows](docs/linux.md#if-no-panel-shows).
- **CS2 crashes right after loading a demo:** some recordings, FACEIT's among them, have a fault CS2 crashes on, with or without the panel. cs-demo-ui plays a fixed copy and says so; it's deleted when CS2 closes.
- **CS2 crashed, or cs-demo-ui was ended early:** it removes the panel at its next start, or right away with **Remove the HUD from CS2** in the window's ⋯ menu (`cs-demo-ui --restore` in a terminal).
- **The panel couldn't be removed:** the window says why and offers **Try removing again**. **Copy log** puts its lines on the clipboard for a bug report.
- **No panel after a CS2 update:** a CS2 update can need a new cs-demo-ui. Check the [releases page](https://github.com/v-lima95/cs-demo-ui-linux/releases).

## Is it safe?

- cs-demo-ui never asks you to use `sudo`, run anything as root, or sign in to Steam. Something that does isn't this tool. Download it only from the [releases page](https://github.com/v-lima95/cs-demo-ui-linux/releases).
- None of its files connect to the internet.
- The panel is in CS2 only while you watch: the launcher adds it when the demo starts and removes it when CS2 closes. [What it leaves on your PC](docs/linux.md#what-it-leaves).
- Each release lists the SHA-256 of its files and has a GitHub build attestation: [checking a download](docs/linux.md#install).

## How accurate is it?

The panel's numbers are checked tick by tick against a separate demo parser, on demos from HLTV, matchmaking and FACEIT. What each value means: [measurement spec](docs/measurement-spec.md). How it's checked, with the results: [validation](docs/validation.md).

## For developers

Building and checking it: [docs/linux.md](docs/linux.md#build-it-yourself). `tools/check.sh` runs every check CI runs. Releases, and the project's tools: [docs/development.md](docs/development.md).

## Credits and licence

MIT ([LICENSE](LICENSE)). Built on the CS2 plugin of [CS Demo Manager](https://github.com/akiver/cs-demo-manager) by AkiVer (MIT, [plugin/LICENSE](plugin/LICENSE)). A fork of [cs-demo-ui](https://github.com/kauffinger/cs-demo-ui) by Konstantin Auffinger (MIT). Font: Saira Semi Condensed, SIL Open Font License. Everything else inside the download: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). cs-demo-ui isn't made or endorsed by Valve.
