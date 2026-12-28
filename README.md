<p align="center">
  <img src="assets/vanta-banner.svg" alt="Vanta" width="420">
</p>

<p align="center">
  <img height="56" src="https://raw.githubusercontent.com/ArthurSimin/Badgeworks/main/devin_opencode_badge.svg" alt="Made with OpenCode">
  <img height="56" src="https://raw.githubusercontent.com/ArthurSimin/Badgeworks/8a1b2c7416b2803778497d1088ec23d47783235f/devin_google_antigravity_badge.svg" alt="Made with Google Antigravity">
  <img height="56" src="https://raw.githubusercontent.com/ArthurSimin/Badgeworks/8807becf6920d998a8de038f124fe9a3db249d53/devin_codex_badge.svg" alt="Made with Codex">
  <a href="https://arthursimin.github.io/Vanta/"><img height="56" src="https://cdn.jsdelivr.net/npm/@intergrav/devins-badges@3/assets/cozy/documentation/website_vector.svg" alt="Website"></a>
</p>

<p align="center">
  <a href="https://github.com/ArthurSimin/Vanta/actions/workflows/ci.yml"><img src="https://github.com/ArthurSimin/Vanta/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/ArthurSimin/Vanta/releases/latest"><img src="https://img.shields.io/github/v/release/ArthurSimin/Vanta" alt="Release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-AGPL--3.0-7c3aed.svg" alt="License: AGPL-3.0"></a>
</p>

Vanta is a Linux game launcher written in C++17 with Qt 6 Widgets. It keeps a local library of the games you already own, launches native Linux builds and Windows builds through Wine or Proton, discovers runners installed by other launchers, and reports what it finds inside game folders.

Vanta never downloads games or claims that a detected fix actually works.

![Vanta's cover grid with library filters, search and Add game](website/assets/screenshot.svg)

<sub>The preview shows a sample library. A fresh installation starts empty.</sub>

---

## Contents

- [Features](#features)
- [Requirements](#requirements)
- [Installation](#installation)
  - [One-command installation](#one-command-installation)
  - [Arch Linux AUR](#arch-linux-aur)
  - [Prebuilt packages](#prebuilt-packages)
- [Building from source](#building-from-source)
- [Installing](#installing)
- [Usage](#usage)
  - [Adding a game](#adding-a-game)
  - [Big-picture mode](#big-picture-mode)
  - [Backup and restore](#backup-and-restore)
  - [Prefix layout](#prefix-layout)
  - [Environment rules](#environment-rules)
  - [Runner management](#runner-management)
  - [Tool wrappers](#tool-wrappers)
  - [Mods and BepInEx](#mods-and-bepinex-1)
  - [Launch logs](#launch-logs)
  - [Update notifications](#update-notifications)
- [Data locations](#data-locations)
- [Privacy](#privacy)
- [Limitations](#limitations)
- [Credits](#credits)
- [Development](#development)
- [Contributing](#contributing)
- [Translations](#translations)
- [License](#license)

## Features

### Game library

- **One library for everything.** Add a game by pointing Vanta at its executable. The game folder is taken from the executable's parent directory. Native, Wine, Proton, Flatpak and custom-wrapper launches are supported from the same window.
- **Quick add.** Pick one or more executables and Vanta creates the entries at once, using the default runner and options from Settings. Every entry stays editable.
- **Drag and drop.** Drop executables anywhere on the window to add them.
- **Categories.** Sort games into groups of your own, shown in the sidebar.
- **Configuration profiles.** Save a runner setup under a name and apply it to other games, or to every new one.
- **Big-picture mode.** Browse and launch from the sofa with a controller, the arrow keys or a mouse.
- **Desktop shortcuts.** Put a game in the application menu or on the desktop.
- **Backup and restore.** Keep the library, settings and covers in one file.
- **Automatic platform detection.** Windows binaries are detected through their PE headers, not just their file extensions. Windows executables start with your default runner, which is Proton unless you change it.
- **Background scanning.** Every game is inspected on a worker thread through `QtConcurrent`. Results are cached in `scan-cache.json`, keyed by game ID and validated against the game path, folder modification time and selected executable.
- **Runner discovery.** Vanta finds Wine and Proton builds installed by Steam, including extra Steam libraries, Lutris, Heroic and Bottles, including their Flatpak variants.
- **Runner installation.** Install system Wine through your distribution's package manager or download portable Wine and GE-Proton releases.
- **Grid and list views.** Browse a cover grid with small, medium or large covers and badges, or switch to a compact sortable table.
- **Guided tour.** An eight-step spotlight tutorial runs on first start and can be replayed from the sidebar or Settings.

### Wine and Proton tools

- **umu-launcher.** Run Proton games through umu so their protonfixes can apply without Steam.
- **gamescope, GameMode and MangoHud.** Configure these tools individually for each game or use the global Settings defaults.
- **Custom wrappers.** Configure custom runner paths, wrapper commands and arguments.

### Mods and BepInEx

- **BepInEx detection.** Find BepInEx installations and inspect their plugins and patchers.
- **Safe mod toggling.** Enable or disable mods by renaming files between `.dll` and `.dll.disabled`. DLL contents are never modified.
- **Local imports.** Add individual DLL files or ZIP archives.
- **Thunderstore browser.** Browse communities, search packages, resolve dependencies and install mods directly into game folders.
- **Automatic backups.** Existing files are backed up before they are replaced.

### Covers and appearance

- **Cover art from Steam and SteamGridDB.** Search for game artwork and choose the image you want.
- **Release-aware matching.** Steam artwork matching checks the release to avoid using another game's sequel, prequel or spin-off artwork.
- **Real source icons.** Steam, GOG, Epic, EA and Ubisoft entries use bundled brand marks, recoloured to match the active theme.
- **Themes.** Choose System, Light, Dark or Follow system colors.
- **Desktop integration.** On Qt 6.5 and newer, the System theme follows `QStyleHints::colorScheme()` and switches live when the desktop changes. On Qt 6.2–6.4 it follows the palette's lightness instead.

### Diagnostics and transparency

- **Honest diagnostics.** Launch failures retain the composed command line, prefix path and OnlineFix patch log.
- **Launch logs.** Every launch stores runner output and diagnostics in a terminal-styled viewer.
- **Release notifications.** Check GitHub for newer releases without automatic updates.
- **No telemetry.** Vanta has no analytics, telemetry or user accounts.

### OnlineFix support

Vanta ports the launcher-side behaviour of OnlineFix Linux, including signature detection, INI updates with backups, the FreeTP app-ID swap, `ExtraProtection=false`, the Photon Newtonsoft link and launch-only Wine DLL overrides.

If Steam is closed when an OnlineFix launch starts, Vanta asks what to do instead of starting the client behind your back.

See [ONLINEFIX.md](ONLINEFIX.md).

---

## Requirements

### Build dependencies

- C++17 compiler:
  - GCC 11 or newer
  - Clang 14 or newer
- CMake 3.21 or newer
- Qt 6.2 or newer with:
  - Widgets
  - Svg
  - Concurrent
  - Network
- zlib development files
- Ninja (recommended) or Make

Qt 6.2 is the minimum supported version. Vanta avoids newer APIs where possible, but a portable binary must also be built against the Qt 6.2 baseline: linking against a newer Qt can require newer Qt symbols even when the source avoids them, and that binary will not start on Ubuntu 22.04.

On Qt 6.2 through 6.4, the System theme falls back to the palette's lightness because `QStyleHints::colorScheme()` arrived in Qt 6.5. Follow system colors uses the palette on every Qt version.

### Runtime requirements

Wine and/or Proton are only needed to launch Windows games. Vanta starts and runs without them.

Official prebuilt packages and the one-command installer currently target x86_64 Linux.

---

## Installation

### One-command installation

The installer checks the newest release, detects your distribution and determines whether Vanta is already installed.

It displays the detected system and planned action before changing anything.

```bash
curl -fsSL https://raw.githubusercontent.com/ArthurSimin/Vanta/main/scripts/install.sh | sh
```

**Security note:** This command downloads and executes the installer script. If you prefer to inspect it first, download and read `scripts/install.sh` before running it.

The installer:

- Verifies the downloaded release using its SHA-256 checksum.
- Detects existing Vanta installations.
- Selects a package format based on your distribution.
- Uses `pkexec`, `sudo` or `doas` when necessary.
- Falls back to the portable tarball when no supported package manager is available.
- Asks for confirmation before installing or updating.

The installer is written in POSIX `sh`.

#### Installer options

Skip the confirmation prompt:

```bash
curl -fsSL https://raw.githubusercontent.com/ArthurSimin/Vanta/main/scripts/install.sh | sh -s -- --yes
```

Force a reinstall, even when the installed version is already current or newer:

```bash
curl -fsSL https://raw.githubusercontent.com/ArthurSimin/Vanta/main/scripts/install.sh | sh -s -- --force
```

Preview the installation plan. This still fetches the latest release metadata, but skips the package download and installation:

```bash
curl -fsSL https://raw.githubusercontent.com/ArthurSimin/Vanta/main/scripts/install.sh | sh -s -- --dry-run
```

Display all available options:

```bash
curl -fsSL https://raw.githubusercontent.com/ArthurSimin/Vanta/main/scripts/install.sh | sh -s -- --help
```

### Arch Linux AUR

Arch Linux, Manjaro and CachyOS users can install Vanta from the AUR using their preferred helper.

```bash
yay -S vanta
```

Or:

```bash
paru -S vanta
```

The AUR package builds the current release from source, so your helper can keep it updated alongside the rest of your system.

### Prebuilt packages

Download the appropriate package from [GitHub Releases](https://github.com/ArthurSimin/Vanta/releases).

Prebuilt packages are attached to every release and built on Ubuntu 22.04 against Qt 6.2. This provides a common baseline for supported distribution families.

| Distribution | Package |
|---|---|
| Debian 12+, Ubuntu 22.04+ | `vanta_<version>_amd64.deb` |
| Fedora, openSUSE, RHEL | `vanta-<version>-1.x86_64.rpm` |
| Arch, Manjaro, CachyOS | `vanta-<version>-1-x86_64.pkg.tar.zst` |
| Other x86_64 distributions | `vanta-<version>-linux-x86_64.tar.gz` |

#### Installing packages

Debian and Ubuntu:

```bash
sudo apt install ./vanta_<version>_amd64.deb
```

Fedora:

```bash
sudo dnf install ./vanta-<version>-1.x86_64.rpm
```

openSUSE:

```bash
sudo zypper install ./vanta-<version>-1.x86_64.rpm
```

Arch Linux and derivatives:

```bash
sudo pacman -U vanta-<version>-1-x86_64.pkg.tar.zst
```

Packages are unsigned. Verify the checksum before installing:

```bash
sha256sum -c SHA256SUMS --ignore-missing
```

#### Portable tarball

The tarball contains the same installation tree, rooted inside the archive instead of `/usr`.

```bash
tar -xzf vanta-<version>-linux-x86_64.tar.gz
sudo cp -a vanta-<version>-linux-x86_64/usr/. /usr/local/
```

---

## Building from source

Vanta uses CMake and supports Ninja or Make.

### Debian and Ubuntu

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build \
    qt6-base-dev qt6-svg-dev libqt6svg6-dev \
    libgl1-mesa-dev zlib1g-dev

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Fedora

```bash
sudo dnf install gcc-c++ cmake ninja-build \
    qt6-qtbase-devel qt6-qtsvg-devel \
    mesa-libGL-devel zlib-devel

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Arch Linux and derivatives

```bash
sudo pacman -S --needed base-devel cmake ninja \
    qt6-base qt6-svg mesa zlib

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Other distributions

Install the equivalent development packages for:

- A C++17 compiler
- CMake
- Qt 6.2 or newer with Widgets, Svg, Concurrent and Network
- zlib development files
- OpenGL development libraries

Then configure and build:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

The resulting executable is:

```text
build/vanta
```

The build enables `-Wall -Wextra`, `QT_NO_CAST_FROM_ASCII`, `QT_NO_CAST_TO_ASCII` and `QT_USE_QSTRINGBUILDER`.

### Installing

```bash
sudo cmake --install build --prefix /usr/local
```

This installs:

| File | Destination |
|---|---|
| `vanta` | `<prefix>/bin/vanta` |
| `vanta.svg` | `<prefix>/share/icons/hicolor/scalable/apps/vanta.svg` |
| `vanta.desktop` | `<prefix>/share/applications/vanta.desktop` |
| `vanta-servicemenu.desktop` | `<prefix>/share/kio/servicemenus/vanta.desktop` |
| `README.md` | `<prefix>/share/doc/vanta/` |
| `ONLINEFIX.md` | `<prefix>/share/doc/vanta/` |
| `AGENTS.md` | `<prefix>/share/doc/vanta/` |
| `LICENSE` | `<prefix>/share/doc/vanta/` |

To install into your home directory instead:

```bash
cmake --install build --prefix "$HOME/.local"
```

Run Vanta from your application menu or with:

```bash
vanta
```

---

## Usage

### Adding a game

Press **Add game** (`Ctrl+N`) or the `+` button in the header.

The editor contains five tabs:

- **General** — name, source, executable, arguments, working folder, cover image and categories. There is no separate game folder field: the folder is always the executable's parent directory.
- **Runner** — profile, runner type, platform, runner path, prefix folder, WineD3D, native Wayland, Steam overlay, SteamLinuxRuntime wrapping, BepInEx compatibility, DLL overrides and wrapper arguments.
- **Tools** — umu-launcher, GameMode, MangoHud and gamescope, each either following the Settings default or overridden for this game, plus gamescope arguments.
- **OnlineFix** — per-game mode (Auto, Force, Disabled), detection, app IDs, fix folder and Photon folder.
- **Environment** — one `KEY=VALUE` pair per line. Blank lines and lines starting with `#` are ignored.

Point the executable row at a `.exe` and Vanta selects your default runner plus the Windows platform automatically. A native Linux binary selects Native instead.

These are defaults and can be changed in the Runner tab.

#### Quick add

Quick add skips the editor. Open it from the arrow beside **Add game**, from the main menu, or with `Ctrl+Shift+N`, then choose one or more executables.

- Windows executables use the runner, build and Proton options from **Settings → Adding games**. Without a chosen build, Vanta uses the newest GE-Proton it finds, or the newest other Proton build.
- Native Linux executables run directly and must be marked as executable.
- The name comes from the file, or from the game folder when the file name says little, as with `Game.exe`.
- A file that is already in the library is selected instead of being added twice.

Changing the defaults never changes games you already added.

You can also drop executables from a file manager anywhere on the window. A folder is not searched; drop the executable inside it.

#### File manager and command line

In KDE's Dolphin, right-click an executable and choose **Add to Vanta**. In other file managers, use **Open with** and choose Vanta. Both use Quick add, and so does the command line:

```bash
vanta "/path/to/Game.exe"
```

Only one Vanta window runs at a time. Starting it again brings the open window forward and hands it the files.

| Option | Effect |
|---|---|
| `--launch <game id>` | Starts a game from the library. Desktop shortcuts use this. |
| `--big-picture` | Opens in big-picture mode. |
| `--version` | Prints the version. |

#### Desktop shortcuts

Right-click a game and choose **Create shortcut** to put it in the application menu or on the desktop. The shortcut starts the game through Vanta, so its runner, tools and playtime work as usual. GNOME may ask you to allow a new desktop icon to launch.

Removing a game from the library also removes the shortcuts Vanta made for it. Shortcuts you made yourself are never touched.

#### Categories

Right-click a game and choose **Categories**, or type names separated by commas in the editor. Each category gets a sidebar entry while at least one game uses it, and searching for its name finds its games.

#### Configuration profiles

A profile stores the runner and build, the Proton options, the tool choices, the gamescope arguments and the environment variables. It holds nothing specific to one game, such as a prefix or DLL overrides.

- **Save:** set up a Windows game in the editor and press **Save as profile…** in the Runner tab.
- **Apply:** choose the profile in the Runner tab, or right-click a game and choose **Apply profile**. Environment variables are added to the game's own; everything else is replaced.
- **Use for new games:** choose a default profile in **Settings → Adding games**, where profiles can also be removed.

Changing or removing a profile does not change games it was applied to. If its build is no longer installed, Vanta uses another one and says so.

#### Cover art

The cover row has a **Find cover art…** button that searches the Steam store and SteamGridDB.

The artwork picker:

- Offers the game's own Steam library artwork first when a matching release is found.
- Displays SteamGridDB grids with their dimensions and authors.
- Supports fuzzy name matching.
- Shows a full-size preview before saving.
- Streams thumbnails as they arrive.

For example, a typo like "Testris" can still resolve to "Tetris Ultimate".

Steam matching is release-checked, so a sequel, spin-off or prequel does not supply another game's Steam artwork. The SteamGridDB fallback matches by name similarity.

Covers are downloaded automatically for new games unless you disable this in **Settings → Covers**.

#### Launching games

Double-click a card to launch.

Right-click a card for:

- Play or stop
- Game details
- Edit
- Favourites
- Rescan
- Cover art
- OnlineFix
- Folder actions

Selecting a game fills the detail strip along the bottom with its cover, name, last played date and total playtime, plus a **Launch** button.

The arrow beside Launch opens the same menu as right-clicking the card.

#### OnlineFix indicators

When a fix signature is present, the **OnlineFix** chip next to the game name is enabled by default. Clicking it allows you to launch without the fix for one run.

Setting the game's OnlineFix mode to **Disabled** hides the chip, card badge and other OnlineFix markers because the launch will ignore the fix.

The game details sheet still reports what was detected and explains that the mode is off.

Nothing is applied silently. Every file Vanta modifies is backed up first, and detection is never proof that a fix works.

See [ONLINEFIX.md](ONLINEFIX.md).

### Big-picture mode

Press `F11`, choose **Big picture** in the main menu, or start Vanta with `--big-picture`.

| Action | Controller | Keyboard |
|---|---|---|
| Move | D-pad or left stick | Arrow keys |
| Play or stop | A | `Enter` |
| Leave | B | `Esc` |
| Favorite | X or Y | `F` |
| Switch list | LB / RB | `Tab` or `Page Up` / `Page Down` |

The names follow an Xbox controller; others use the buttons in the same positions. The controller only works in big-picture mode, and Vanta ignores it while a game has the focus. Vanta reads `/dev/input/js*`, so the kernel's `joydev` module has to be available.

### Backup and restore

**Back up library…** in the main menu writes your games, settings, profiles and covers to one `.vantabackup` file. Game files, prefixes and your SteamGridDB key are not included.

**Restore library…** replaces the current library and settings after asking. Vanta first saves what you have to `$XDG_CONFIG_HOME/vanta/backups/`, and keeps the key and window size of this computer. Paths are restored as they were, so games stored elsewhere on a new computer need their executable chosen again.

### Prefix layout

If you do not set a prefix folder, Vanta uses `Vanta Prefix` next to the game executable.

- Wine uses `Vanta Prefix/pfx` as `WINEPREFIX`.
- Proton uses `Vanta Prefix` as `STEAM_COMPAT_DATA_PATH`.
- Proton teardown uses `Vanta Prefix/pfx`.

### Environment rules

Vanta starts from the current process environment, applies the environment stored for the game, prepends the forced DXVK override chain, appends stored overrides, and finally adds the OnlineFix and BepInEx modules.

The following keys are managed by Vanta and rejected in the editor because changing them would break the launch:

```text
WINEPREFIX
WINEDLLOVERRIDES
WINEDEBUG
STEAM_COMPAT_DATA_PATH
STEAM_COMPAT_CLIENT_INSTALL_PATH
PROTON_USE_WINED3D
PROTON_ENABLE_WAYLAND
STEAMAPPID
STEAMGAMEID
STEAMOVERLAYGAMEID
ENABLE_VK_LAYER_VALVE_STEAM_OVERLAY_1
LD_PRELOAD
GAMEID
PROTONPATH
```

### Runner management

Open **Settings → Runners** or **Main menu → Download runners…**.

#### System Wine

Uses the package manager detected from your distribution:

- `apt-get`
- `dnf`
- `pacman`
- `zypper`
- `apk`
- `eopkg`
- `xbps-install`

Vanta runs it directly when it is root, otherwise through `pkexec`, then through `sudo -n`.

If no elevation path works, Vanta shows the exact command to run yourself and offers the portable Wine build instead.

When no known package manager is found, only the portable options remain.

#### Portable Wine

Downloads the latest Kron4ek Wine build, using WoW64. The download is typically around 100 MB.

#### GE-Proton

Downloads the latest GloriousEggroll release, usually around 550 MB.

#### Runner storage

Managed runners are unpacked under:

```text
$XDG_DATA_HOME/vanta/runners/{wine,proton}
```

They appear in the editor immediately after installation.

Downloads use `QNetworkAccessManager` with progress reporting, cancellation and size/`bin/` sanity checks after extraction.

### Tool wrappers

Games can be wrapped with four tools:

- umu-launcher
- gamescope
- GameMode
- MangoHud

Each game chooses **Always on**, **Always off** or **Use the default** in its Tools tab.

**Settings → Tools** sets the defaults for games that follow them.

#### umu-launcher

umu-launcher replaces Vanta's Proton command so the game's protonfixes apply without Steam.

It only runs Proton builds containing a `toolmanifest.vdf` file. Without one, the launch stops and names the reason instead of running plain Proton while the toggle still says umu.

Vanta checks the umu fix index before offering an installation. An entry lists workarounds umu applies; it is not a promise that the game works.

When umu is missing and a Proton game asks for it, the launch offers to install it from the official zipapp release under:

```text
$XDG_DATA_HOME/vanta/tools/umu/
```

The zipapp needs only the system `python3`, so it works without root.

A `umu-run` installed by your distribution is used first and is never touched by Vanta. **Remove** in Settings only deletes Vanta's own copy.

#### gamescope, GameMode and MangoHud

These tools wrap the runner from the outside, in this order:

```text
gamescope <arguments> -- gamemoderun mangohud <runner>
```

Your own wrapper command from the Runner tab stays outermost.

Vanta never downloads gamescope, MangoHud or GameMode. Those tools must come from your distribution.

A wrapper that is not installed is written to the launch log, and the launch continues without it.

### Mods and BepInEx

Right-click a Windows game and choose **Mods…**, or open the same dialog from **Game details**.

Vanta looks for BepInEx next to the executable and in the game folder. It reports whether common doorstop files are present:

```text
winhttp.dll
doorstop_config.ini
.doorstop_version
```

#### Enable and disable

Every plugin and patcher is listed with its kind and state.

You can toggle a mod by ticking its row, pressing **Toggle**, or pressing Space on a selected row.

Toggling renames files between:

```text
name.dll
name.dll.disabled
```

The DLL bytes are never modified and nothing is deleted. Symbolic links are never followed or renamed.

#### Add mod file

**Add mod file…** imports a single `.dll` or `.zip`.

ZIP archives are inspected in memory first. Entries are mapped into:

- `BepInEx/plugins`
- `BepInEx/patchers`
- `BepInEx/config`
- The game root

`BepInExPack/` wrappers are stripped, and documentation files such as `manifest.json`, `README.md` and `CHANGELOG.md` are skipped.

The archive reader rejects ZIP64, encrypted entries, absolute paths, `..` traversal and symbolic links, so it cannot write outside the game folder.

#### Thunderstore browser

**Browse Thunderstore…** opens the community browser.

It can:

- Guess the community from the game name or remember the one you pick.
- List packages and search by name.
- Show versions and dependencies.
- Resolve dependencies and install packages.
- Accept pasted package links.

Additional behavior:

- When `BepInExPack` appears as a dependency and BepInEx is already installed, it is skipped.
- `r2modman` is refused because it is a mod manager, not a BepInEx plugin.
- Installing `BepInExPack` is the supported way to bootstrap a game without a loader.
- If BepInEx is already present, Vanta asks before replacing installed core DLLs and backs them up.
- A dependency pinned to an unavailable release is installed at the newest available release, and the result reports the substitution.

#### Backups

If an installation would overwrite an existing file, Vanta asks first and copies the old file to:

```text
BepInEx/.vanta-backups/<timestamp>/
```

The dialog reports the backup folder.

Every package is parsed and validated before the first write. Files are then written one at a time, so a failure partway through can leave new files and completed replacements in place; replaced originals are in the backup folder and can be restored from there.

Enabling BepInEx compatibility (`winhttp=n,b`) remains a per-game setting in the Runner tab.

Vanta turns it on the first time it finds BepInEx for a game you launch, and the launch plan only applies it while BepInEx files are actually present.

### Launch logs

Every launch keeps its output, trimmed to the final 60,000 characters so a verbose session cannot grow a log without bound. Earlier output of such a launch is not kept after the game exits.

Open logs through:

- Right-click a game → **Logs…**
- Main menu → **Logs…**
- Game details → **Logs…**

The terminal-styled viewer shows the newest launch by default. Use the launch dropdown to switch between earlier launches for the same game.

Each log includes:

- Game, runner, start and finish time.
- Exit code and result.
- The exact command Vanta composed.
- Working directory.
- Environment overrides.
- Launch-plan diagnostics.
- Process output, with `stderr` separated.

The viewer opens scrolled to the newest line.

#### Wine output

**Settings → Runners → Wine log detail** controls what Wine writes:

| Setting | Behavior |
|---|---|
| Off | `WINEDEBUG=-all` |
| Errors only | Default: `-all,err+all` |
| Warnings and errors | More detailed diagnostic output |
| Everything (verbose) | Full Wine output |

The default suppresses Wine's `fixme` chatter to keep real failures readable.

#### Storage

Logs live under:

```text
$XDG_DATA_HOME/vanta/logs/<game id>/
```

Each launch gets a plain text file. The newest 20 launches per game are kept and older ones are pruned.

The viewer only reads files inside the log directory. **Clear logs** deletes stored logs of that game and nothing else.

#### Crashes and native games

When a game exits with a non-zero code or crashes, Vanta offers to open the log for that launch.

A close from the Play button is reported as stopped, not crashed.

Native games have their output captured the same way. Their Logs entry appears once a log exists.

A log records what Vanta ran and what the process printed. It cannot prove why a game failed.

### Update notifications

Vanta checks GitHub for the newest release once, a couple of seconds after startup.

You can also manually check through:

**Main menu → Check for updates…**

The request uses:

```text
https://api.github.com/repos/ArthurSimin/Vanta/releases/latest
```

When a newer release is available, a banner appears above the library with its version and an **Open release page** button.

Vanta does not download or install updates itself. Packages belong to your distribution, and replacing package-managed files would conflict with it.

Dismissing the banner hides it for the current session. Checking manually brings it back.

Version comparison is numeric per segment:

- `1.0.10` is newer than `1.0.9`.
- `1.0.3-beta` is older than `1.0.3`.
- `1.0.3-1` is considered equal to `1.0.3`.

A build without a numeric version, such as a development build from the working tree, skips the check.

A failed check is reported in the status bar only when you requested it manually.

---

## Data locations

Vanta follows the XDG Base Directory specification.

| Purpose | Path |
|---|---|
| Library | `$XDG_CONFIG_HOME/vanta/library.json` |
| Settings | `$XDG_CONFIG_HOME/vanta/settings.json` |
| Copies made before a restore | `$XDG_CONFIG_HOME/vanta/backups/` |
| Scan cache | `$XDG_CACHE_HOME/vanta/scan-cache.json` |
| Managed runners | `$XDG_DATA_HOME/vanta/runners/` |
| Managed umu-launcher | `$XDG_DATA_HOME/vanta/tools/umu/` |
| Downloaded cover art | `$XDG_DATA_HOME/vanta/covers/` |
| Launch logs | `$XDG_DATA_HOME/vanta/logs/<game id>/` |
| Shortcut icons | `$XDG_DATA_HOME/vanta/icons/` |
| Application menu shortcuts you create | `$XDG_DATA_HOME/applications/vanta-game-*.desktop` |

All JSON is written atomically using `QSaveFile`.

If a file becomes corrupted, Vanta quarantines it next to the original and starts with defaults instead of overwriting your data.

---

## Privacy

Vanta makes network requests in exactly five situations.

1. **Release checks.** Vanta checks the public GitHub releases API at startup and when you manually request an update check. The request sends no information about you or your library.

2. **Runner downloads.** Downloading a runner requires GitHub release metadata and the release asset.

3. **Cover art.** Searching Steam sends the game name to the Steam store. Searching SteamGridDB sends the game name and an API key in the `Authorization` header: Vanta's built-in key, or the one you enter in Settings → Covers. After a match, Vanta requests artwork using the matched Steam app ID or SteamGridDB game ID. Disable automatic cover fetching in Settings → Covers to keep lookups manual.

4. **Thunderstore.** Browsing and installing packages sends the community slug, package or search text you entered, and the package downloads themselves. Opening the mod manager alone makes no request.

5. **umu-launcher.** Installing umu reads GitHub release metadata and downloads its zipapp. The installation offer can also check umu's fix index using the game's Steam app ID and nothing else.

These requests only happen when their corresponding features are used or their relevant prompts appear.

**Vanta has no telemetry, analytics or user accounts.**

Everything else is local. The scanner reads file names, sizes, timestamps and, for Windows executables, PE header architecture. Where it finds a matching OnlineFix file, it also reads that INI and `winmm.txt` or `dlllist.txt` to extract app IDs and module names.

---

## Limitations

Vanta reports what it knows without making unsupported claims.

- **OnlineFix:** Vanta cannot verify whether an OnlineFix configuration works. Detection is filename- and INI-based. A matching signature may be unrelated, and a working fix may be missed. Vanta does not patch executables or download fix files.
- **Playtime:** Playtime is measured while Vanta is running the game. Launching outside Vanta is not tracked.
- **Steam integration:** Vanta discovers Steam libraries and the Steam Linux Runtime and can start Steam when you ask it to through the OnlineFix prompt. It is not a Steam client and does not read Steam credentials.
- **Cover matching:** Matching is heuristic. A title that shares a name with a sequel or spin-off can resolve to the wrong entry. The editor shows the matched name before saving, and you can browse for another image.
- **BepInEx:** The mod manager understands BepInEx 5 and 6 layouts by filename. It cannot tell whether a plugin actually loads, matches the game version or is compatible with the installed BepInEx build.
- **Thunderstore:** Support covers BepInEx communities. Games using a different loader, such as MelonLoader, and packs that only ship `r2modman` are not supported.
- **umu-launcher:** umu runs the game's protonfixes but cannot tell whether a fix applies to your game build. An entry in the fix index does not prove that a game works. A game without a known app ID is passed to umu as a non-Steam entry.
- **External tools:** gamescope, MangoHud and GameMode are host programs Vanta launches, not parts of Vanta. A missing program is logged and the game starts without it. umu clears `LD_PRELOAD` inside a gamescope session, so MangoHud may remain hidden in that combination.
- **Updates:** The update check only reports newer releases. Vanta does not download or install them, and cannot tell whether your distribution has packaged that version yet.

---

## Credits

- [OnlineFix Linux (OFLL)](https://github.com/ZzEdovec/onlinefix-linux) by **ZzEdovec** — Vanta's launcher-side OnlineFix behavior is a port of this project.
- [Qt 6](https://www.qt.io/)
- [CMake](https://cmake.org/)
- [Ninja](https://ninja-build.org/)

The Vanta logo and interface glyphs are original to Vanta.

The Steam, GOG, Epic Games, EA and Ubisoft marks under `resources/icons/brand/` come from [Simple Icons](https://simpleicons.org/) (CC0 1.0). These marks remain trademarks of their respective owners and are used only to identify game stores.

---

## Development

Vanta is written in C++17 and uses Qt 6 Widgets.

The project uses CMake and supports Ninja and Make.

The source is organized around a separation between core logic and the Qt Widgets interface:

```text
src/
├── core/    # Application logic; no Qt Widgets
└── ui/      # Qt Widgets interface
```

The architecture has an important boundary:

- `src/core` contains application logic and must not depend on Qt Widgets.
- `src/ui` contains Qt Widgets and must not directly handle file I/O or spawn processes.

Build and contribution conventions are documented in:

- [AGENTS.md](AGENTS.md) — authoritative project instructions, architecture rules and coding conventions.
- [CLAUDE.md](CLAUDE.md) — supplementary guidance for Claude users.

### Tests

The core has unit tests that run without a display and only touch temporary directories:

```bash
cmake -S . -B build -G Ninja -DVANTA_BUILD_TESTS=ON
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

### Continuous integration

GitHub Actions runs the CI workflow on pushes to `main`, pull requests and manual dispatches.

The workflow:

- Builds Release configurations with GCC and Clang.
- Uses Qt 6.2.4.
- Fails if compiler warnings or errors are found.
- Runs the unit tests.
- Runs a headless startup smoke test using Xvfb and isolated XDG directories.

See [GitHub Actions](https://github.com/ArthurSimin/Vanta/actions) for build results.

---

## Contributing

Contributions are welcome!

Before making changes, read [AGENTS.md](AGENTS.md). It contains the authoritative project architecture, coding conventions, development requirements and safety rules.

When submitting a pull request:

1. Explain what your change does.
2. Keep changes consistent with the existing architecture.
3. Build the project and test your changes.
4. Include relevant testing details in your pull request.
5. Update documentation when behavior or user-facing features change.

Please avoid introducing placeholders, unfinished implementations or undocumented behavior.

---

## Translations

The interface currently includes translations for:

- Russian
- Portuguese (Brazil)
- Portuguese
- Spanish

Additional language catalogs are in progress.

Translations are community-maintained. See [docs/TRANSLATIONS.md](docs/TRANSLATIONS.md) to improve an existing translation or add a language.

---

## License

Vanta is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0)**.

See [LICENSE](LICENSE) for the full license text.

Because the OnlineFix behavior is derived from OnlineFix Linux (OFLL), which is also licensed under AGPL-3.0, the same license applies to this project.
