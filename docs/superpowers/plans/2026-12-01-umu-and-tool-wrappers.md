# umu-launcher and Tool Wrappers Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let Vanta run a Proton game through umu-launcher, add per-game gamescope/MangoHud/GameMode toggles with Settings defaults, and offer to install umu when a game wants it and it is missing.

**Architecture:** Two new core units own the umu side: `UmuLauncher` (discovery, game id, Proton directory, fix-index lookup) and `UmuInstaller` (download, extract, verify, remove), both with no widget or network code inside `LaunchPlanBuilder`. `LaunchPlanBuilder` gains an umu branch and a wrapper-composition step that runs where `preArguments` already runs. The UI gains a Tools tab in the game editor and in Settings, plus an install dialog driven from the editor and from the launch path.

**Tech Stack:** C++17, Qt 6.2 Widgets/Network/Concurrent, CMake + Ninja, zlib.

**Spec:** `docs/superpowers/specs/2026-12-01-umu-and-tools-design.md`

## Global Constraints

- Qt 6.2 is the floor. Any newer API needs a `QT_VERSION_CHECK` guard and a fallback.
- `QT_NO_CAST_FROM_ASCII`, `QT_NO_CAST_TO_ASCII` and `QT_USE_QSTRINGBUILDER` are defined: every literal is `QStringLiteral(...)` or `QLatin1String(...)`.
- Zero warnings with `-Wall -Wextra`. No raw owning pointers. No `Q_OBJECT` in a `.cpp`.
- Every user-facing string goes through `Vanta::tr("...")`, complete sentences, no exclamation marks, no claims that a fix or wrapper works.
- Stored tokens (`default`/`on`/`off`, JSON keys, env var names) stay English and never go through `tr`.
- New sources go into `VANTA_SOURCES` in `CMakeLists.txt` or they are not compiled.
- `core` never includes a Widgets header.
- `LaunchPlanBuilder` never spawns a process and never touches the network. All process and network work lives in `UmuInstaller`, `UmuLauncher::versionString()` (called from the editor only) and the dialogs.
- The repo has no unit-test target, so behavioural checks use a throwaway harness outside the tree (recipe in Task 1, step 2). Nothing is committed from it.

## Review Focus

- A game kept on umu while its runner is switched to Wine, Flatpak or Custom: it must launch normally, with one diagnostic line, and must not fail.
- A wrapper binary removed after the toggle was set: the launch must still succeed without it.
- `gamescopeArguments` containing a stray `--`: the command must not end up with two `--` separators.
- A non-numeric or empty app id: the fix lookup must make no request and the dialog must say it could not check, not that no entry exists.
- Vanta's managed `umu-run` deleted while a game still has umu on: the launch degrades to plain Proton with a diagnostic, and no crash.

---

### Task 1: `ToolToggle` tokens

**Files:**
- Modify: `src/core/Types.h`
- Modify: `src/core/Types.cpp`

**Interfaces:**
- Produces: `enum class ToolToggle { UseDefault, AlwaysOn, AlwaysOff }`, `QString toolToggleName(ToolToggle)`, `ToolToggle toolToggleFromName(const QString &)`, `bool resolveToolToggle(ToolToggle value, bool defaultValue)`.

- [ ] **Step 1: Add the enum and declarations**

In `Types.h`, next to `WineLogLevel`:

```cpp
enum class ToolToggle { UseDefault, AlwaysOn, AlwaysOff };
```

with the stored-name pair beside the other `*Name` declarations, and the resolver next to `runnerIsWineLike`:

```cpp
QString toolToggleName(ToolToggle value);
ToolToggle toolToggleFromName(const QString &name);
// UseDefault reads the caller's Settings flag; the explicit values win over it.
bool resolveToolToggle(ToolToggle value, bool defaultValue);
```

- [ ] **Step 2: Build the throwaway harness**

Create `/tmp/opencode/umu-harness/CMakeLists.txt` with `CMAKE_AUTOMOC ON`, Qt6 Core found via `find_package(Qt6 6.2 REQUIRED COMPONENTS Core)`, and one target that links `main.cpp` plus the core sources it needs from the repo:

```cmake
add_executable(harness main.cpp
    ${VANTA}/src/core/Game.cpp ${VANTA}/src/core/Types.cpp ${VANTA}/src/core/I18n.cpp
    ${VANTA}/src/core/LaunchPlan.cpp ${VANTA}/src/core/OnlineFix.cpp
    ${VANTA}/src/core/IniFile.cpp ${VANTA}/src/core/RunnerDetector.cpp
    ${VANTA}/src/core/SteamPrecondition.cpp)
```

with `VANTA` a cache variable set to the repo root, and `target_compile_definitions(harness PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII QT_USE_QSTRINGBUILDER)`.

- [ ] **Step 3: Write the failing check in `main.cpp`**

```cpp
expect(toolToggleFromName(QStringLiteral("on")) == ToolToggle::AlwaysOn, "on");
expect(toolToggleFromName(QStringLiteral("off")) == ToolToggle::AlwaysOff, "off");
expect(toolToggleFromName(QStringLiteral("default")) == ToolToggle::UseDefault, "default");
expect(toolToggleFromName(QStringLiteral("nonsense")) == ToolToggle::UseDefault, "unknown falls back");
expect(toolToggleName(ToolToggle::AlwaysOff) == QStringLiteral("off"), "name");
expect(resolveToolToggle(ToolToggle::UseDefault, true) == true, "default true");
expect(resolveToolToggle(ToolToggle::UseDefault, false) == false, "default false");
expect(resolveToolToggle(ToolToggle::AlwaysOff, true) == false, "explicit off wins");
expect(resolveToolToggle(ToolToggle::AlwaysOn, false) == true, "explicit on wins");
```

- [ ] **Step 4: Run it and confirm it fails to build**

Run: `cmake -S /tmp/opencode/umu-harness -B /tmp/opencode/umu-harness/build -DVANTA="$PWD" && cmake --build /tmp/opencode/umu-harness/build`
Expected: compile errors for the three missing symbols.

- [ ] **Step 5: Implement the three functions in `Types.cpp`**

Stored tokens are `default`, `on`, `off`. `toolToggleFromName` returns `UseDefault` for anything else, so an unknown token from a future version cannot silently turn a wrapper on.

- [ ] **Step 6: Run the harness**

Run: `cmake --build /tmp/opencode/umu-harness/build && /tmp/opencode/umu-harness/build/harness`
Expected: every line passes, exit 0.

- [ ] **Step 7: Commit**

```bash
git add src/core/Types.h src/core/Types.cpp
git commit -m "feat: add a three-state toggle for per-game tools"
```

---

### Task 2: Game and Settings fields

**Files:**
- Modify: `src/core/Game.h`
- Modify: `src/core/Game.cpp`

**Interfaces:**
- Consumes: `ToolToggle`, `resolveToolToggle` from Task 1.
- Produces: `Game::umuEnabled(const AppSettings &) const`, `Game::gameModeEnabled(const AppSettings &) const`, `Game::mangoHudEnabled(const AppSettings &) const`, `Game::gamescopeEnabled(const AppSettings &) const`; `Game::gamescopeArguments`; `AppSettings::defaultUmu`, `defaultGameMode`, `defaultMangoHud`, `defaultGamescope`, `defaultGamescopeArguments`.

- [ ] **Step 1: Add the failing check**

```cpp
Game g;
AppSettings s;
expect(!g.umuEnabled(s), "off by default");
s.defaultUmu = true;
expect(g.umuEnabled(s), "inherits the default");
g.umuToggle = ToolToggle::AlwaysOff;
expect(!g.umuEnabled(s), "explicit off beats the default");
s.defaultUmu = false;
g.umuToggle = ToolToggle::AlwaysOn;
expect(g.umuEnabled(s), "explicit on beats the default");

const QJsonObject round = Game::fromJson(g.toJson()).toJson();
expect(round.value(QStringLiteral("umuToggle")).toString() == QStringLiteral("on"), "toggle persists");
g.gamescopeArguments = QStringLiteral("-f -W 1920 -H 1080");
const QJsonObject args = Game::fromJson(g.toJson()).toJson();
expect(args.value(QStringLiteral("gamescopeArguments")).toString() == g.gamescopeArguments, "args persist");
const Game legacy = Game::fromJson(QJsonObject{});
expect(legacy.umuToggle == ToolToggle::UseDefault, "missing key is the default");
```

- [ ] **Step 2: Run it and confirm it fails**

Expected: `uumuEnabled` is not a member of `Game`.

- [ ] **Step 3: Add the fields**

In `Game`, above `struct AppSettings`, add `struct AppSettings;` and the five members next to `useSteamRuntime`, plus the four resolvers declared in the struct and defined in `Game.cpp` as one-line `resolveToolToggle` calls.

In `AppSettings`, next to `wineLogLevel`, add the five defaults (booleans `false`, the arguments string empty).

- [ ] **Step 4: Persist them**

`toJson` inserts `umuToggle`, `gameModeToggle`, `mangoHudToggle`, `gamescopeToggle` through `toolToggleName`, and `gamescopeArguments`. `fromJson` reads them through `toolToggleFromName` with `UseDefault` as the fallback, and `gamescopeArguments` as a plain string. `AppSettings` gains `defaultUmu`, `defaultGameMode`, `defaultMangoHud`, `defaultGamescope` and `defaultGamescopeArguments` the same way. No schema bump: a missing key is the old behaviour.

- [ ] **Step 5: Run the harness**

Expected: every line passes.

- [ ] **Step 6: Commit**

```bash
git add src/core/Game.h src/core/Game.cpp
git commit -m "feat: store per-game tool toggles and their defaults"
```

---

### Task 3: `UmuLauncher` discovery

**Files:**
- Create: `src/core/UmuLauncher.h`
- Create: `src/core/UmuLauncher.cpp`
- Modify: `CMakeLists.txt` (add both to `VANTA_SOURCES`)
- Modify: `/tmp/opencode/umu-harness/CMakeLists.txt` (add the new `.cpp`)
- Test: `/tmp/opencode/umu-harness/main.cpp`

**Interfaces:**
- Consumes: `Game` from Task 2.
- Produces:
  - `namespace UmuLauncher`:
    - `QString managedRoot()` → `<GenericDataLocation>/vanta/tools/umu`
    - `QString managedExecutable()` → `managedRoot() + "/umu-run"`
    - `QString systemExecutable()` → `QStandardPaths::findExecutable("umu-run")`
    - `QString executable()` → system copy if any, else the managed copy if it is an executable file, else empty
    - `bool isManaged()` → `executable() == managedExecutable()`
    - `QString gameIdFor(const Game &game)` → `realAppId`, else `fakeAppId`, else `umu-<slug(name)>`, else `umu-<game.id>`
    - `QString protonDirectoryFor(const QString &protonCommand)` → the directory holding `toolmanifest.vdf`, or empty
    - `QString versionString(const QString &executable)` → first line of `--version`, cached per path, empty on failure

- [ ] **Step 1: Write the failing checks**

```cpp
Game g;
g.realAppId = QStringLiteral("292030");
expect(UmuLauncher::gameIdFor(g) == QStringLiteral("292030"), "real app id wins");
g.realAppId.clear();
g.fakeAppId = QStringLiteral("480");
expect(UmuLauncher::gameIdFor(g) == QStringLiteral("480"), "fake app id second");
g.fakeAppId.clear();
g.name = QStringLiteral("The Witcher 3: Wild Hunt");
expect(UmuLauncher::gameIdFor(g) == QStringLiteral("umu-the-witcher-3-wild-hunt"), "slug last");
g.name = QStringLiteral("!!!"); g.id = QStringLiteral("abc");
expect(UmuLauncher::gameIdFor(g) == QStringLiteral("umu-abc"), "slugless name falls back to the id");
```

and, using a temporary directory that contains a fake `proton` script and a `toolmanifest.vdf`:

```cpp
expect(UmuLauncher::protonDirectoryFor(dir + QStringLiteral("/proton")) == dir, "script directory");
remove(dir + QStringLiteral("/toolmanifest.vdf"));
expect(UmuLauncher::protonDirectoryFor(dir + QStringLiteral("/proton")).isEmpty(), "no manifest");
```

- [ ] **Step 2: Run it and confirm it fails**

Expected: `UmuLauncher` is not declared.

- [ ] **Step 3: Implement the namespace**

`protonDirectoryFor` accepts either a directory or a `proton` script path: when the path is a file, use its directory, then its parent; return the first directory that contains a readable `toolmanifest.vdf`, otherwise empty. `versionString` runs the executable with `--version`, 3 s timeout, returns the first line trimmed. `gameIdFor`'s slug keeps `[a-z0-9]`, turns every other run into a single `-`, and trims `-` from both ends.

- [ ] **Step 4: Register the files and run**

Add `src/core/UmuLauncher.cpp` and `src/core/UmuLauncher.h` to `VANTA_SOURCES`, add the `.cpp` to the harness target, then run the harness.
Expected: every line passes, including the two `protonDirectoryFor` cases.

- [ ] **Step 5: Commit**

```bash
git add src/core/UmuLauncher.h src/core/UmuLauncher.cpp CMakeLists.txt
git commit -m "feat: discover umu-launcher and the Proton build it needs"
```

---

### Task 4: Fix-index lookup

**Files:**
- Create: `src/core/UmuFixLookup.h`
- Create: `src/core/UmuFixLookup.cpp`
- Modify: `CMakeLists.txt`
- Test: `/tmp/opencode/umu-harness/main.cpp`

**Interfaces:**
- Produces: `class UmuFixLookup : public QObject` with `explicit UmuFixLookup(QObject *parent = nullptr)`, `void check(const QString &appId)`, and `void finished(const QString &appId, bool found, const QString &error)`.

- [ ] **Step 1: Write the failing check**

With a `QSignalSpy`-free hand-rolled `QEventLoop` and a 30 s guard:

```cpp
// Not numeric: no request is made and the caller is told it could not check.
UmuFixLookup lookup;
QString seenError; bool seenFound = true; bool done = false;
QObject::connect(&lookup, &UmuFixLookup::finished,
                 [&](const QString &, bool found, const QString &error) {
                     seenFound = found; seenError = error; done = true; });
lookup.check(QStringLiteral("not-a-number"));
QCoreApplication::processEvents();
expect(done, "answered without a request");
expect(!seenFound && !seenError.isEmpty(), "a non-serial id reports that it could not check");
```

- [ ] **Step 2: Run it and confirm it fails**

- [ ] **Step 3: Implement**

`check` accepts only `/^\d+$/`; anything else emits `finished(id, false, Vanta::tr("The game has no numeric Steam app id, so the umu fix index cannot be checked."))` and returns. Otherwise it issues one `GET` to

```
https://raw.githubusercontent.com/Open-Wine-Components/umu-protonfixes/master/gamefixes-steam/<id>.py
```

with `setTransferTimeout(20000)` and `QNetworkRequest::UserAgentHeader` matching `UpdateChecker`'s user agent. 200 → `finished(id, true, {})`; 404 → `finished(id, false, {})`; anything else or a network error → `finished(id, false, <message>)`. One reply per `check`, guarded by `deleteLater` on finish and a `QPointer` so a second `check` cancels the first.

- [ ] **Step 4: Register and run the harness**

Expected: the two assertions pass.

- [ ] **Step 5: Commit**

```bash
git add src/core/UmuFixLookup.h src/core/UmuFixLookup.cpp CMakeLists.txt
git commit -m "feat: check the umu fix index for a game's app id"
```

---

### Task 5: The umu branch in `LaunchPlan`

**Files:**
- Modify: `src/core/LaunchPlan.h`
- Modify: `src/core/LaunchPlan.cpp`
- Test: `/tmp/opencode/umu-harness/main.cpp`

**Interfaces:**
- Consumes: `UmuLauncher::executable()`, `UmuLauncher::gameIdFor`, `UmuLauncher::protonDirectoryFor`, `Game::umuEnabled`.
- Produces on `LaunchPlan`: `bool umuRequested`, `bool umuApplied`, `bool umuMissing`, `QString umuExecutable`, `QString umuGameId`.

- [ ] **Step 1: Write the failing checks**

Build a `Game` with `runner = Proton`, a real `runnerPath` pointing at a temp Proton directory containing `toolmanifest.vdf` and a `proton` script, and a temp executable. Then:

```cpp
Game g = protonGame();            // helper in the harness
AppSettings s;
s.defaultUmu = true;

// umu is not installed in the harness environment: request recorded, launch still valid.
LaunchPlan plain = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(plain.umuRequested && plain.umuMissing, "missing umu is reported");
expect(!plain.umuApplied, "not applied");
expect(plain.program.endsWith(QStringLiteral("/proton")), "falls back to plain Proton");
expect(diagnosticsContain(plain, QStringLiteral("umu")), "the fallback is explained");

// umu present: the command goes through it and the prefix is handed over.
QString fakeUmu = writeFakeUmu();   // executable script echoing its argv
qputenv("PATH", (QFileInfo(fakeUmu).absolutePath() + ':' + qgetenv("PATH")));
LaunchPlan umu = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(umu.umuApplied, "applied");
expect(umu.program == fakeUmu, "umu-run is the program");
expect(umu.arguments.first() == g.executable, "the game is its argument");
expect(umu.environment.value(QStringLiteral("GAMEID")) == QStringLiteral("292030"), "game id");
expect(umu.environment.value(QStringLiteral("PROTONPATH")) == protonDir, "proton path");
expect(umu.environment.value(QStringLiteral("WINEPREFIX")) == LaunchPlanBuilder::effectiveWinePrefix(g), "prefix");
expect(!umu.environment.contains(QStringLiteral("STEAM_COMPAT_DATA_PATH")), "umu derives it");
expect(!umu.environment.contains(QStringLiteral("LD_PRELOAD")), "no overlay preload");

// A build without toolmanifest.vdf fails the launch.
remove(protonDir + QStringLiteral("/toolmanifest.vdf"));
LaunchPlan broken = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(!broken.isValid() && error.contains(QStringLiteral("toolmanifest.vdf")), "broken build is named");

// umu on a non-Proton runner is ignored, never fatal.
Game wine = g;
wine.runner = RunnerType::Wine;
wine.umuToggle = ToolToggle::AlwaysOn;
LaunchPlan ignored = LaunchPlanBuilder::build(wine, s, OnlineFixInfo(), false, false, &error);
expect(ignored.isValid(), "a stale toggle does not break the launch");
expect(!ignored.umuRequested, "not requested for wine");
expect(diagnosticsContain(ignored, QStringLiteral("Proton")), "the reason is stated");
```

- [ ] **Step 2: Run and confirm the failures**

- [ ] **Step 3: Implement the branch**

In the Proton arm of `build`, before the plain `proton run` command is assembled: when `game.umuEnabled(settings)`, set `umuRequested`. Resolve `UmuLauncher::executable()`; when empty, set `umuMissing` and append:

```
"umu-launcher was requested for this launch but is not installed. Launching with plain Proton."
```

then fall through to the existing Proton path. When it is present, resolve `UmuLauncher::protonDirectoryFor(proton)`; when empty, set `*error` to `Vanta::tr("umu-launcher needs a Proton build with a toolmanifest.vdf file. %1 has none. Choose another build in the Runner tab.").arg(proton)` and return `{}`. Otherwise set `umuApplied`, `umuExecutable`, `umuGameId`, build `command << umu << executable << postArgs`, and set `GAMEID`, `PROTONPATH`, `WINEPREFIX` to `plan.winePrefix`, keeping `WINEDLLOVERRIDES` and `WINEDEBUG`. Skip `STEAM_COMPAT_DATA_PATH`, `STEAM_COMPAT_CLIENT_INSTALL_PATH`, the overlay block and the SteamLinuxRuntime block, each with its own one-line diagnostic in the wording already used for skipped features.

The umu check runs only inside the Proton arm. For every other runner, when `game.umuEnabled(settings)` is true, append one diagnostic and continue:

```
"umu-launcher is enabled for this game, but it only runs Proton builds. The game starts with the configured runner."
```

This is the stale-toggle case: the user switched the runner after setting umu, and the launch must not fail because of it.

- [ ] **Step 4: Run the harness**

Expected: every assertion passes.

- [ ] **Step 5: Commit**

```bash
git add src/core/LaunchPlan.h src/core/LaunchPlan.cpp
git commit -m "feat: launch Proton games through umu-launcher"
```

---

### Task 6: Wrapper composition

**Files:**
- Modify: `src/core/LaunchPlan.cpp` (after `plan.program` is set, before the `preArguments` block)
- Modify: `src/core/UmuLauncher.h` / `.cpp` if a shared resolver helps — not required
- Test: `/tmp/opencode/umu-harness/main.cpp`

**Interfaces:**
- Consumes: `Game::gamescopeEnabled`, `gameModeEnabled`, `mangoHudEnabled`.
- Produces: the wrapper order `[preArguments] [gamescope <args> --] [gamemoderun] [mangohud] <runner>`.

- [ ] **Step 1: Write the failing checks**

```cpp
AppSettings s;
Game g = nativeGame();               // runner Native, executable is /bin/true
makeFakeTool(QStringLiteral("gamescope"));
makeFakeTool(QStringLiteral("gamemoderun"));
makeFakeTool(QStringLiteral("mangohud"));

g.gamescopeToggle = ToolToggle::AlwaysOn;
g.mangoHudToggle = ToolToggle::AlwaysOn;
g.gameModeToggle = ToolToggle::AlwaysOn;
g.gamescopeArguments = QStringLiteral("-f -W 1920 -H 1080");
LaunchPlan p = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(p.program == fakePath(QStringLiteral("gamescope")), "gamescope outermost");
expect(p.arguments.mid(0, 5) == QStringList{QStringLiteral("-f"), QStringLiteral("-W"),
        QStringLiteral("1920"), QStringLiteral("-H"), QStringLiteral("1080")}, "args verbatim");
expect(p.arguments.at(5) == QStringLiteral("--"), "one separator");
expect(p.arguments.at(6) == fakePath(QStringLiteral("gamemoderun")), "gamemode inside gamescope");
expect(p.arguments.at(7) == fakePath(QStringLiteral("mangohud")), "mangohud inside gamemode");

// A user-supplied trailing -- is not doubled.
g.gamescopeArguments = QStringLiteral("-f --");
p = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(p.arguments.count(QStringLiteral("--")) == 1, "no doubled separator");

// preArguments stays outermost.
g.preArguments = QStringLiteral("gamemoderun");
p = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(p.program.endsWith(QStringLiteral("gamemoderun")), "user wrapper outermost");
expect(p.arguments.at(0).endsWith(QStringLiteral("gamescope")), "gamescope next");

// A missing wrapper is a diagnostic, not a failure.
g.preArguments.clear();
remove(fakePath(QStringLiteral("mangohud")));
p = LaunchPlanBuilder::build(g, s, OnlineFixInfo(), false, false, &error);
expect(p.isValid(), "launch still valid");
expect(diagnosticsContain(p, QStringLiteral("mangohud")), "explained");
```

- [ ] **Step 2: Run and confirm the failures**

- [ ] **Step 3: Implement**

After `plan.program` and `plan.arguments` are assigned and before the `preArguments` block, wrap from the inside out: prepend `mangohud`, then `gamemoderun`, then `gamescope` plus its split arguments plus one `--`. Resolve each name with `QStandardPaths::findExecutable`; on failure append `Vanta::tr("%1 was requested for this launch, but it was not found on PATH. Launching without it.").arg(name)` and skip it. Split `gamescopeArguments` with `splitArguments`, and drop one trailing `--` if the user typed it.

When `plan.umuApplied` and a gamescope toggle and `MangoHud` are all on, append:

```
"MangoHud was requested together with gamescope and umu-launcher. umu-launcher clears LD_PRELOAD inside a gamescope session, so the overlay may not appear."
```

This is a fact about the tools, stated once, not a promise either way.

- [ ] **Step 4: Run the harness**

Expected: every assertion passes.

- [ ] **Step 5: Commit**

```bash
git add src/core/LaunchPlan.cpp
git commit -m "feat: wrap launches with gamescope, MangoHud and GameMode"
```

---

### Task 7: `UmuInstaller`

**Files:**
- Create: `src/core/UmuInstaller.h`
- Create: `src/core/UmuInstaller.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `class UmuInstaller : public QObject` with `bool busy() const`, `void install()`, `void remove()`, and signals `busyChanged(bool)`, `progress(const QString &)`, `finished(const QString &message)`, `failed(const QString &message)`. Static: `QString versionOf(const QString &executable)`.

- [ ] **Step 1: Implement the release fetch**

`GET https://api.github.com/repos/Open-Wine-Components/umu-launcher/releases/latest`, read `tag_name` and the `assets` array, and select the asset whose name ends with `-zipapp.tar`. Missing tag or asset → `failed(...)` naming what was absent.

- [ ] **Step 2: Download, extract, verify**

Download to a `QTemporaryDir`. Extract with `QStandardPaths::findExecutable("tar")` and `tar -xf <archive> -C <dir> umu/umu-run`; a non-zero exit fails with the process output. Then run `<dir>/umu/umu-run --version` and require exit 0 with output starting `umu-launcher version`; anything else fails and includes the output.

- [ ] **Step 3: Commit it atomically**

Create `<GenericDataLocation>/vanta/tools/umu` with `QDir().mkpath`, write to `umu-run.new` in that directory, `setPermissions` to `ReadOwner|WriteOwner|ExeOwner|ReadGroup|ExeGroup|ReadOther|ExeOther`, then `QFile::rename` over `umu-run`. On any failure, remove the temporary file and emit `failed`. `remove()` deletes `managedExecutable()` and the directory when it is empty, then emits `finished`.

- [ ] **Step 4: Verify by hand**

Run the real app, open Settings → Tools (Task 10) once it exists, or, until then, drive `UmuInstaller` from a scratch Qt Widgets `QCoreApplication` in the harness: install, confirm `UmuLauncher::isManaged()`, confirm `versionOf(managedExecutable())` starts with `umu-launcher version`, then `remove()` and confirm `UmuLauncher::executable()` is empty.
Expected: all four hold. Report the actual version string in the commit body.

- [ ] **Step 5: Commit**

```bash
git add src/core/UmuInstaller.h src/core/UmuInstaller.cpp CMakeLists.txt
git commit -m "feat: install and remove umu-launcher without root"
```

---

### Task 8: The install dialog

**Files:**
- Create: `src/ui/UmuInstallDialog.h`
- Create: `src/ui/UmuInstallDialog.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `UmuInstaller`, `UmuFixLookup`.
- Produces: `class UmuInstallDialog : public VantaDialog` with `UmuInstallDialog(const QString &gameName, const QString &appId, QWidget *parent = nullptr)`, `bool installed() const`, and static `bool offer(const QString &gameName, const QString &appId, QWidget *parent)`.

- [ ] **Step 1: Build the dialog**

Follow `RunnerInstallDialog`: a `VantaDialog` with a title, a body label, a `QProgressBar`, a status label and **Install**/**Not now** buttons. On show, run `UmuFixLookup::check(appId)` and set the body text from the result:

- found → `Vanta::tr("umu-launcher is not installed. This game has an entry in the umu fix database. Vanta can install umu-launcher for you.")`
- not found or could not check → `Vanta::tr("umu-launcher is not installed. Vanta can install it for you. No fix entry was confirmed for this game, so it may not change how the game runs.")`

Include the game name in both. Disable **Install** until the lookup answers, and leave **Install** enabled when the lookup fails with an error, because a failed check is not a reason to block an install.

- [ ] **Step 2: Wire the installer**

**Install** → `m_installer->install()`, progress lines into the status label, `finished` → set `m_installed = true` and `accept()`, `failed` → show the message, re-enable both buttons, and keep the dialog open. Escape and **Not now** reject. `offer()` constructs, `exec()`s and returns `installed()`.

- [ ] **Step 3: Verify by hand under Xvfb**

With `XDG_*` redirected to `/tmp/opencode/umu-ui`, `DISPLAY=:99`, `QT_QPA_PLATFORM=xcb`, drive `UmuInstallDialog::offer("Test", "292030", nullptr)` from a scratch main. Expected: the "entry in the umu fix database" wording appears, Install succeeds, `offer()` returns true, and `$XDG_DATA_HOME/vanta/tools/umu/umu-run --version` prints a version.

- [ ] **Step 4: Commit**

```bash
git add src/ui/UmuInstallDialog.h src/ui/UmuInstallDialog.cpp CMakeLists.txt
git commit -m "feat: offer to install umu-launcher when a game wants it"
```

---

### Task 9: Tools tab in the game editor

**Files:**
- Modify: `src/ui/AddEditDialog.h`
- Modify: `src/ui/AddEditDialog.cpp`

**Interfaces:**
- Consumes: `ToolToggle`, `Game::*Enabled`, `UmuLauncher`, `UmuInstallDialog::offer`.
- Produces: nothing later tasks consume.

- [ ] **Step 1: Add the tab**

`buildToolsTab()` called after `buildRunnerTab()`, added as `Vanta::tr("Tools")`. One row per tool: a `QComboBox` with three items — `Vanta::tr("Use the default (on)")` or `Vanta::tr("Use the default (off)")` depending on the current `AppSettings` flag, then `Vanta::tr("On")`, `Vanta::tr("Off")` — with the `ToolToggle` value as item data, and a status `QLabel` under it. The gamescope row adds a `QLineEdit` for the arguments, enabled only while gamescope is effectively on, placeholder `-f -W 1920 -H 1080`. The umu row adds a **Install umu-launcher** button, visible only when `UmuLauncher::executable()` is empty, wired to `UmuInstallDialog::offer(game.name, appId, this)`.

- [ ] **Step 2: Fill the status lines**

`updateToolsUi()` sets each label to the resolved binary path and whether it is the system copy or Vanta's, or `Vanta::tr("Not found on PATH.")`. For umu, add `UmuLauncher::versionString(...)` when available. Call it from `updateRunnerUi()` and after a successful install.

- [ ] **Step 3: Gate umu on the runner**

In `updateRunnerUi()`, disable the umu combo and its button when the runner is not Proton, and enable the gamescope arguments field only while gamescope resolves on.

- [ ] **Step 4: Load and save**

`loadGame` sets the combos from the game's toggles and the arguments field; `collectGame` (the save path around `game.preArguments = ...`) writes them back.

- [ ] **Step 5: Verify by hand under Xvfb**

Redirect `XDG_*`, start Xvfb, run the app, open a game's editor, and check: the default labels follow Settings; switching Runner to Wine disables the umu row; turning umu on with umu absent shows the status and the Install button; saving and reopening keeps the choice; `library.json` carries the five new keys.

- [ ] **Step 6: Commit**

```bash
git add src/ui/AddEditDialog.h src/ui/AddEditDialog.cpp
git commit -m "feat: add a Tools tab to the game editor"
```

---

### Task 10: Tools tab in Settings

**Files:**
- Modify: `src/ui/SettingsDialog.h`
- Modify: `src/ui/SettingsDialog.cpp`

**Interfaces:**
- Consumes: `UmuInstaller`, `UmuLauncher`.
- Produces: the four defaults and the managed-copy removal.

- [ ] **Step 1: Build the tab**

A `Vanta::tr("Tools")` tab with four checkboxes (`defaultUmu`, `defaultGameMode`, `defaultMangoHud`, `defaultGamescope`), a `QLineEdit` for `defaultGamescopeArguments`, and a help label saying a game can override each default. Add a `UmuLauncher::versionString` status line for umu.

- [ ] **Step 2: Add install and remove**

**Install umu-launcher** when absent, enabled after `UmuInstallDialog::offer`, and **Remove** only while `UmuLauncher::isManaged()`, calling `m_umuInstaller->remove()` and refreshing. A system `umu-run` shows its path and no Remove button.

- [ ] **Step 3: Persist**

`loadFromSettings` and `saveAndAccept` handle the five new fields.

- [ ] **Step 4: Verify by hand under Xvfb**

Open Settings → Tools with and without a managed install; confirm the Remove button appears only for the managed copy and that the defaults survive a restart.

- [ ] **Step 5: Commit**

```bash
git add src/ui/SettingsDialog.h src/ui/SettingsDialog.cpp
git commit -m "feat: add tool defaults and umu removal to Settings"
```

---

### Task 11: The offer on the launch path

**Files:**
- Modify: `src/ui/MainWindow.cpp`

**Interfaces:**
- Consumes: `UmuInstallDialog::offer`, `Game::umuEnabled`, `UmuLauncher::executable`.

- [ ] **Step 1: Insert the check**

At the top of `continueLaunchWithPolicy`, before the Steam branch:

```cpp
if (m_pendingUmuPrompted)
    return;              // the policy dialog can re-enter this function
m_pendingUmuPrompted = true;
const Game game = m_library.gameById(m_pendingGameId);
if (game.runner == RunnerType::Proton && game.umuEnabled(m_library.settings())
    && UmuLauncher::executable().isEmpty()) {
    if (!UmuInstallDialog::offer(game.name, UmuLauncher::gameIdFor(game), this)) {
        setStatusMessage(Vanta::tr("Launching without umu-launcher."), 7000);
    }
}
```

then fall through to the existing body. Add `bool m_pendingUmuPrompted = false;` next to `m_pendingApplyFix` and reset it wherever `m_pendingApplyFix` is reset; the launch path is single-threaded, so a plain `bool` is right.

- [ ] **Step 2: Verify by hand under Xvfb**

Enable umu on a Proton game with no umu installed and press Play. Expected: the offer appears before any Steam prompt; **Not now** continues on plain Proton with the status line and a launch-log line explaining it; **Install** installs, then the launch proceeds in the same flow with the umu command in the log.

- [ ] **Step 3: Commit**

```bash
git add src/ui/MainWindow.cpp
git commit -m "feat: offer umu-launcher at launch when a game needs it"
```

---

### Task 12: Translations, version and full verification

**Files:**
- Modify: `translations/*.ts`, `resources/i18n/*.qm`
- Modify: `CMakeLists.txt`, `src/Version.h`
- Modify: `website/index.html`, `README.md` if they describe runners

- [ ] **Step 1: Refresh the catalogs**

Run: `./scripts/update-translations.sh`
Expected: new strings appear in every `.ts`, the shipped `.qm` files are rebuilt, and `git status` shows only the changed catalogs.

- [ ] **Step 2: Bump the version**

Feature release → `1.7.0` in `set(VANTA_VERSION ...)` and the `VANTA_VERSION` fallback in `src/Version.h`, plus every version mention in `website/index.html`.

- [ ] **Step 3: Clean build**

```bash
rm -rf build && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVANTA_VERSION=1.7.0
cmake --build build -j"$(nproc)" 2>&1 | tee /tmp/opencode/build.log
grep -i "warning" /tmp/opencode/build.log
```
Expected: the build succeeds and `grep` finds nothing.

- [ ] **Step 4: Headless smoke test**

```bash
export XDG_CONFIG_HOME=/tmp/opencode/vanta-test/config XDG_DATA_HOME=/tmp/opencode/vanta-test/data XDG_CACHE_HOME=/tmp/opencode/vanta-test/cache
Xvfb :99 -screen 0 1600x900x24 & echo $! > /tmp/opencode/xvfb.pid
DISPLAY=:99 QT_QPA_PLATFORM=xcb ./build/vanta
```
Expected: the window appears, a game can be added and edited, and the Tools tabs behave. Kill through the saved PID.

- [ ] **Step 5: Full harness pass**

Run the harness once more after the last commit.
Expected: every assertion passes.

- [ ] **Step 6: Commit and open the PR**

```bash
git add -A
git commit -m "chore: release 1.7.0 with umu-launcher and tool wrappers"
```

Then push a branch, open the PR, and post `@coderabbitai review` as the repository requires.

---

# Part 2: Motion

Independent of Part 1 in code, shipped in the same release. The existing
`AppSettings::animations` switch (Settings → Appearance) already gates every
other animation through `ThemeManager::animationsEnabled()`, so new motion
plugs into it rather than adding a second toggle.

What already moves, and therefore is not in scope: dialog fade-in
(`VantaDialog::showEvent`), card hover lift (`GameCard::hoverProgress`), sidebar
hover (`Sidebar::animateHover`), and the detail strip slide (`GameSelectionBar`).

What still snaps: switching between the grid and the list, and swapping the
library content when the sidebar filter changes. Both are the same stack, so one
mechanism covers them.

### Task 13: Shared motion helper

**Files:**
- Modify: `src/ui/Common.h`, `src/ui/Common.cpp`

**Interfaces:**
- Produces: `namespace UiMotion` with `void fadeIn(QWidget *widget, ThemeManager *theme, int duration = 160)` and `void crossFade(QStackedWidget *stack, int index, ThemeManager *theme, int duration = 160)`.

- [ ] **Step 1: Implement `fadeIn`**

When `theme` is null or `theme->animationsEnabled()` is false, do nothing and leave the widget opaque. Otherwise attach a `QGraphicsOpacityEffect` set to 0, animate it to 1 with `OutCubic`, and remove the effect and delete it on finish, so no widget keeps a per-frame effect after the transition.

- [ ] **Step 2: Implement `crossFade`**

Call `stack->setCurrentIndex(index)` immediately, then `fadeIn(stack->currentWidget(), theme, duration)`. The outgoing page is not animated: two simultaneous opacity effects on a stacked widget costs more than the transition is worth, and the sequence reads as a settle, not a flicker.

- [ ] **Step 3: Verify by hand under Xvfb**

Toggle Settings → Appearance → animations off and confirm nothing animates; on, and confirm both helpers run once without leaving an effect attached.

- [ ] **Step 4: Commit**

```bash
git add src/ui/Common.h src/ui/Common.cpp
git commit -m "feat: add a shared fade helper for page transitions"
```

### Task 14: Crossfade the grid and list switch

**Files:**
- Modify: `src/ui/LibraryView.cpp`

- [ ] **Step 1: Route the page change through `crossFade`**

`updatePage()` currently sets the stack index directly. When the index actually changes, call `UiMotion::crossFade(m_stack, index, theme)`. `LibraryView` already receives a `ThemeManager`; use `setAnimationsEnabled`'s existing wiring if it holds one, otherwise pass the theme through the setter the view already has.

- [ ] **Step 2: Do not animate on first show**

Guard on the stack having a current widget already, so the initial page is not faded in behind the window.

- [ ] **Step 3: Verify by hand under Xvfb**

Toggle the view with the toolbar action and with the keyboard, with animations on and off.

- [ ] **Step 4: Commit**

```bash
git add src/ui/LibraryView.cpp
git commit -m "feat: fade between the grid and the list"
```

### Task 15: Fade the library content when the filter changes

**Files:**
- Modify: `src/ui/LibraryView.cpp`

- [ ] **Step 1: Fade on a content swap**

In the method that repopulates the visible view after the sidebar selection changes, call `UiMotion::fadeIn` on the viewport once the new model is in place.

- [ ] **Step 2: Skip the fade when the content did not change**

A refresh that produces the same game list should not blink. Compare the ids of the previous and new list and fade only when they differ.

- [ ] **Step 3: Verify by hand under Xvfb**

Click through several sidebar filters quickly and confirm the view settles without strobing, both with animations on and off.

- [ ] **Step 4: Commit**

```bash
git add src/ui/LibraryView.cpp
git commit -m "feat: fade the library when the filter changes"
```

### Task 16: Release notes and version, Part 2

- [ ] **Step 1: Fold the motion work into the same 1.7.0 release**

Part 1 and Part 2 are both user-visible features, so the version is unchanged at `1.7.0`; the release notes name both.

- [ ] **Step 2: Confirm the toggle is discoverable**

The Settings → Appearance checkbox already exists. Confirm its label and help text say that turning animations off makes every transition instant, including the new ones.