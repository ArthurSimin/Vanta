# umu-launcher and per-game tool wrappers

Date: 2026-12-01
Status: implemented in 1.7.0

## Problem

Vanta can launch Windows games through anything it finds on the system, but it
has no way to run a Proton build the way Steam does outside Steam itself. That
misses the protonfixes that umu-launcher applies, so games that need a fix
start exactly as broken as they would under a bare Proton.

Vanta also has one generic `preArguments` field for wrappers. Users who want
gamescope, MangoHud or GameMode have to hand-write a wrapper string per game,
remember the argument order, and lose the ability to toggle them.

## Approaches

**How umu gets installed.**

1. *Managed zipapp.* Vanta downloads the official zipapp into its own data
   directory. No root, every distribution, uninstallable from Vanta, and a
   system `umu-run` still wins when present. Chosen.
2. *Distro package through the package manager.* Reuses `RunnerInstaller`'s
   existing path, but needs root, only works where the distribution packages
   umu, and lags behind. Rejected as the only method because it turns "want
   umu" into a system-wide change on a machine where that might not be allowed.
3. *Package first, zipapp fallback.* Best of both, two install paths, two
   failure modes, and two things to test. Rejected for this round; the ordering
   in the discovery step already prefers a system copy if one arrives later.

**How gamescope is configured.**

1. *Empty arguments, editable field.* Plain nested window by default, per-game
   arguments for anything else. Chosen: no surprise fullscreen takeover.
2. *`-f` by default.* Usually looks right, occasionally traps the user in a
   fullscreen window with the wrong resolution. Rejected.
3. *`-f -W 1920 -H 1080` by default.* Looks native on a common desktop, wrong
   on HiDPI and ultrawide. Rejected for the same reason.

**Where the toggles live.**

1. *Per-game only.* Smallest surface, but the user asked for a default so they
   do not repeat the same three clicks.
2. *Global defaults plus per-game override.* Chosen. Each toggle is a
   three-state value, so "inherit" is distinct from "explicitly off" and the
   resolution rule stays one line.

## Goals

1. Run a Proton game through umu-launcher, so protonfixes apply, without
   requiring Steam.
2. Per-game toggles for gamescope, MangoHud and GameMode, plus a default for
   each in Settings.
3. Offer to install umu-launcher when a game wants it and it is missing.
4. Never claim a fix or a wrapper works. Report what was detected and what
   Vanta ran.

## Non-goals

- No store integration, no game download, no automated compatibility work.
- No umu Proton download. If `PROTONPATH` cannot be resolved from a build the
  user already has, the launch stops with a message; umu is not asked to fetch
  a Proton.
- No Steam Deck-specific session handling beyond what umu does itself.

## umu-launcher integration

### Discovery

`UmuLauncher` (core, no widgets) resolves the executable in this order:

1. `umu-run` on `PATH`. A distro package wins, because shadowing a package the
   user installed is surprising and makes updates confusing.
2. `$XDG_DATA_HOME/vanta/tools/umu/umu-run`, the copy Vanta installed.
3. Empty, meaning "not installed".

`isInstalled()` is that resolution not being empty.

### Launch shape

For a Proton game with umu enabled:

```
umu-run <executable> [launch arguments]
```

Environment, on top of what the Proton path already sets:

| Variable | Value |
| --- | --- |
| `GAMEID` | real app id, else `umu-<slug of the game name>` |
| `PROTONPATH` | the directory holding the Proton build's `toolmanifest.vdf` |
| `WINEPREFIX` | `LaunchPlan::prefixBase` — the compat data folder, whose `pfx` Vanta already uses |
| `WINEDLLOVERRIDES` | unchanged, from the existing composition |
| `WINEDEBUG` | unchanged, from `AppSettings::wineLogLevel` |
| `PROTON_USE_WINED3D` | when `Game::wineD3D` |
| `PROTON_ENABLE_WAYLAND` | when `Game::nativeWayland` |

umu reads `WINEPREFIX` when it is set and then sets `STEAM_COMPAT_DATA_PATH` to
the same directory, so the prefix stays where Vanta expects it and playtime,
backups and the mod manager keep working. Proton creates `pfx` inside that
directory; pointing `WINEPREFIX` at the `pfx` itself would create `pfx/pfx`
and strand everything the plain Proton launch installed. Vanta must not set
`STEAM_COMPAT_DATA_PATH` itself in this branch; umu derives it.

`GAMEID` is the identity umu keys its fixes on, so it never uses the fake
overlay app id: that id names a different title and would apply that title's
fixes. A game without a real Steam app id launches as `umu-<slug>`, which umu
treats as a non-Steam entry.

`PROTONPATH` must be a directory containing `toolmanifest.vdf`. It is resolved
from the build the launch would already use — `Game::runnerPath`, and otherwise
the `proton` found on `PATH` — never from a build the user did not choose. When
the resolved command is a script, the directory is the script's own directory,
or its parent when the script sits one level down. A build without a
`toolmanifest.vdf` stops the launch with a message naming the build and the
missing file. That is a configuration error the user can fix by picking another
build in the Runner tab, not a missing optional tool, so it fails rather than
quietly running plain Proton while a visible toggle says otherwise.

Two things are skipped, each with a diagnostic line:

- **Steam overlay preload.** umu re-execs the game inside the Steam Runtime and
  clears `LD_PRELOAD`, so the overlay would not load. The plan says the overlay
  was skipped and why.
- **SteamLinuxRuntime wrapper.** umu brings its own runtime container. Two
  nested runtimes is a failure mode with no upside.

### The install offer

Detecting that a game "has known workarounds" is a verifiable fact, not a
guess. `umu-protonfixes` publishes one file per Steam app id at
`gamefixes-steam/<appid>.py`. `UmuLauncher` performs a single request against
`https://raw.githubusercontent.com/Open-Wine-Components/umu-protonfixes/master/gamefixes-steam/<appid>.py`
and reports whether a fix entry exists. The result is never stored in the
library: it is a yes/no about the moment the check ran.

The offer appears in two places, with the same wording rules:

- when the user turns umu on for a game in the editor, and
- at launch, when a game has umu enabled and it is not installed.

The dialog states only what was checked:

- Fix entry found: "umu-launcher is not installed. This game has an entry in the
  umu fix database. Vanta can install umu-launcher for you."
- Nothing found, or no app id: "umu-launcher is not installed. Vanta can
  install it for you. No fix entry was found for this game, so it may not change
  how the game runs."

Buttons: **Install** and **Not now**. Because a fix entry is a claim about what
umu *may* apply, the dialog never says the game will work afterwards.

**Not now** does not block the launch. It continues with plain Proton and the
plan carries one diagnostic line saying umu was requested but is not installed,
so the launch dialog shows why the game did not go through umu. Missing optional
software the user declined is treated like a missing wrapper, not like a broken
configuration; that is the difference from the `toolmanifest.vdf` case, which
fails because it is a wrong setting rather than an absent tool.

### Installing

`UmuInstaller` follows `RunnerInstaller`'s pattern but needs no root:

1. Read the newest release of `Open-Wine-Components/umu-launcher` from the
   GitHub API.
2. Download `umu-launcher-<version>-zipapp.tar`.
3. Extract `umu/umu-run` into a staging directory and run it with `--version`,
   capturing the output as evidence. A zipapp that cannot run with the system
   `python3` is a failed install, not a broken game.
4. Move it into `$XDG_DATA_HOME/vanta/tools/umu/umu-run` and make it executable.

Uninstall removes that directory only. A system `umu-run` is never touched.

The zipapp is self-contained apart from `python3`, which every distribution
Vanta supports already has. Nothing is written outside the XDG data directory.

## Tool wrappers

### Model

`ToolToggle { UseDefault, AlwaysOn, AlwaysOff }` in `Types.h`, stored as
`useDefault` / `on` / `off`.

`Game` gains:

- `ToolToggle umuToggle`
- `ToolToggle gameModeToggle`
- `ToolToggle mangoHudToggle`
- `ToolToggle gamescopeToggle`
- `QString gamescopeArguments`

`AppSettings` gains `defaultUmu`, `defaultGameMode`, `defaultMangoHud`,
`defaultGamescope` (all false) and `defaultGamescopeArguments`.

Resolution is one function: a per-game `UseDefault` reads the matching settings
flag. A missing JSON key means `UseDefault`, so libraries written by earlier
versions load unchanged and nothing is enabled by surprise.

### Which runners

The three wrappers apply to every runner, including Native. They are generic
command wrappers and `preArguments` already wraps whatever runner a game uses,
so restricting them would take away a combination that works today.

umu is different: it is a Proton launcher and cannot drive Wine, a Flatpak or a
custom command. Its row is disabled unless the runner is Proton, the same way
the Wine-only and Proton-only options are already gated in the editor. If a game
is switched from Proton to another runner while umu is on, the toggle has no
meaning and is ignored with one diagnostic line rather than failing a launch the
user did not change.

### Composition

Wrappers are applied around the assembled runner command, from outside in:

```
[user preArguments] [gamescope <args> --] [gamemoderun] [mangohud] <runner> <exe>
```

Gamescope is outermost so the overlay and GameMode sit inside the compositor
session they need to affect, and the user's own wrapper stays outermost of all,
so an existing configuration keeps its meaning.

The wrappers go outside the SteamLinuxRuntime wrapper, in the same place
`preArguments` is applied today. They are host programs: gamescope on the host
is what the user is actually running, and a gamescope or MangoHud binary inside
the runtime container is a known way to have neither work. So the innermost
element of the diagram is either `steam-runtime -- proton run <exe>` or, with
umu on, `umu-run <exe>`.

One combination is worth naming in the plan: `umu-run` clears `LD_PRELOAD` when
it detects a gamescope session, because that is how it avoids breaking inside
one. MangoHud reaches the game through `LD_PRELOAD`, so a launch with umu,
gamescope and MangoHud all on can lose the overlay. The diagnostic says that
plainly instead of promising an overlay that may not appear.

`preArguments` is untouched and still validated the same way.

A missing wrapper binary is a diagnostic and the launch continues, matching how
the Steam runtime wrapper is handled today: "MangoHud was requested for this
launch, but mangohud was not found on PATH. Launching without it." A wrapper
the user turned on must never turn a working game into a failed launch.

Installer runs (`buildInstallerRun`) never receive wrappers — an installer does
not need a compositor.

### gamescope arguments

Default is empty, which runs a plain nested gamescope window. Guessing `-f` or
a resolution would take over the screen on configurations the user did not ask
for. The per-game arguments field holds whatever the user wants, for example
`-f -W 1920 -H 1080`, and is passed verbatim before `--`. A game that follows
the default and has no arguments of its own uses the default arguments saved in
Settings; a game that overrides the toggle uses only its own field.

## Launch flow

The launch path today is: Play → policy confirmation → optional
`SteamPrecondition` → `applyPatchesAndLaunch` (OnlineFix INI writes) →
`performLaunch`. The umu check goes immediately after the policy confirmation,
before the Steam precondition and before any file is written.

- If umu is effectively on for a Proton game and `UmuLauncher::executable()` is
  empty, the offer dialog runs first.
- **Install** succeeds → the same flow continues from where it paused, not by
  re-entering the launch. Nothing has been written at that point, so there is
  no patch to run twice and no state to unwind.
- **Not now** → the flow continues unchanged; the plan reports the missing tool.

`performLaunch` itself never offers anything. `LaunchPlanBuilder` stays free of
UI and of network requests, so the headless tests keep driving it directly.

## UI

### Add/edit dialog

A new **Tools** tab replaces nothing; it holds four rows. Each row is a label,
a tri-state combo ("Use the default (on)" / "Use the default (off)" / "On" /
"Off", where the default label reflects the current setting), and a status line
naming the resolved binary and where it came from — system or installed by
Vanta — or saying it was not found. The gamescope row adds the arguments field.
When umu is not installed, the umu row offers **Install umu-launcher** instead
of a dead status line.

### Settings

A new **Tools** tab with the four defaults and the default gamescope arguments.
The tab states that a game can override each default.

This is also where the managed umu copy is removed, with a **Remove** button
that appears whenever Vanta's own copy exists, even when a system `umu-run`
currently takes precedence (the button then removes only Vanta's copy). Uninstalling belongs
next to the control that installed it, and the editor is the wrong place for it:
that tab is about one game, while the install is machine-wide. A system
`umu-run` is never removed from either place.

### Details sheet

The launch plan diagnostics already carry the wrapper and umu decisions, so
`GameDetailsDialog` needs no new field. The Gamescope/MangoHud/GameMode/umu
state is visible where the user set it, described as a requested state, never
as a working one.

## Storage

New `Game` keys: `umuToggle`, `gameModeToggle`, `mangoHudToggle`,
`gamescopeToggle`, `gamescopeArguments`. New `AppSettings` keys:
`defaultUmu`, `defaultGameMode`, `defaultMangoHud`, `defaultGamescope`,
`defaultGamescopeArguments`.

All are additive with defaults, so the schema version does not move and no
migration is written.

## Files

New:

- `src/core/UmuLauncher.h/.cpp` — discovery, game id, Proton path, fix lookup.
- `src/core/UmuInstaller.h/.cpp` — release fetch, download, extract, verify,
  uninstall.
- `src/ui/UmuInstallDialog.h/.cpp` — the offer and its progress.

Changed:

- `Types.h/.cpp` — `ToolToggle` and its names.
- `Game.h/.cpp` — the five game fields, five settings fields, JSON.
- `LaunchPlan.h/.cpp` — umu branch, wrapper composition, diagnostics.
- `AddEditDialog.*` — Tools tab.
- `SettingsDialog.*` — Tools tab.
- `MainWindow.*` — launch-time offer and retry.
- `CMakeLists.txt` — new sources.
- `translations/*.ts`, `resources/i18n/*.qm` — refreshed.

## Testing

- Unit-level: `LaunchPlan` composition for each runner and toggle combination,
  `UseDefault` resolution, umu env, missing-wrapper diagnostics, and a
  `toolmanifest.vdf`-less Proton refusing to run under umu. Driven headlessly
  against the real core classes, as the earlier rounds did.
- Manual under Xvfb with throwaway XDG directories: the whole edit → save →
  relaunch path, the install dialog, and an umu launch that reaches umu's own
  error path with no Proton build installed (proving Vanta handed it the right
  environment).
- Zero warnings from a clean Release build.

## Risks

- umu's own runtime download happens on first launch and needs network. That is
  umu's documented behaviour and Vanta reports the process output, so a failure
  is visible rather than silent.
- A distro `umu-run` may be older or newer than the zipapp Vanta knows. Its
  version is read when the editor's Tools tab is shown, never at startup and
  never while building a launch plan, so nothing spawns a process on the launch
  path or in the headless tests.
- `gamefixes-steam` is a moving target. The lookup is a yes/no for the moment it
  ran and is never persisted, so it cannot go stale in the library file.