# Per-game fallback colours Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give every game without a banner a stable, name-derived tile colour, stored in the library so it never changes.

**Architecture:** Core owns the palette, the FNV-1a name hash and the persisted `Game::fallbackColor` slot. The UI placeholder helpers take one base colour and build their existing gradient from it; all four render sites pass the game's resolved colour instead of the theme accent.

**Tech Stack:** C++17, Qt 6.2 floor, Qt Widgets for rendering, CMake/Ninja.

**Spec:** `docs/superpowers/specs/2026-12-01-fallback-colors-design.md`

## Global Constraints

- Qt 6.2 is the API floor. No API newer than 6.2 without a `QT_VERSION_CHECK` guard.
- `QT_NO_CAST_FROM_ASCII` and `QT_NO_CAST_TO_ASCII` are defined: wrap every literal in `QStringLiteral`.
- `-Wall -Wextra`, zero warnings. The review treats warnings as errors.
- `core/` must not include any Widgets header. `QColor` is QtGui and already used by `ThemeManager`.
- No new user-facing strings, so no translation catalog changes.
- Palette is append-only; slots are persisted indexes.
- One logical change per commit, conventional commit prefixes.

## Review Focus

- A stored `fallbackColor` that is negative or outside the palette must fall back to the name hash, never index out of bounds.
- An empty or whitespace-only name must still produce a valid colour and a renderable tile.
- Renaming a saved game must keep the stored slot.
- A `coverPath` pointing at a deleted file must fall through to the game-coloured placeholder.
- The colour must be theme-independent: Light, Dark and System colours all show the same game colour, with the initials still readable.

## File Structure

- `src/core/Game.h` — `Game::fallbackColor` field, `fallbackColorIndex()`, palette/hash API.
- `src/core/Game.cpp` — palette table, hash, resolution, JSON read/write.
- `src/ui/IconFactory.h` / `.cpp` — placeholder helpers take one base colour.
- `src/ui/GameCard.cpp`, `GameSelectionBar.cpp`, `GameListView.cpp`, `GameDetailsDialog.cpp` — pass the game colour.
- `/tmp/opencode/fallback-harness/` — throwaway core harness, not committed.
- `docs/superpowers/specs/2026-12-01-fallback-colors-design.md` — approved design.
- `CMakeLists.txt`, `src/Version.h`, `website/index.html` — 1.8.0 release metadata.

---

### Task 1: Core palette, hash and persistence

**Files:**
- Modify: `src/core/Game.h`
- Modify: `src/core/Game.cpp`
- Test: `/tmp/opencode/fallback-harness/main.cpp` (throwaway)

**Interfaces:**
- Produces:
  - `int gameFallbackColorCount();` returns `12`.
  - `int gameFallbackColorIndexForName(const QString &name);` returns `0..11`.
  - `QColor gameFallbackColor(int index);` returns a palette colour; out-of-range indexes clamp to slot 0.
  - `int Game::fallbackColorIndex() const;` returns the stored slot when valid, otherwise the name hash.
  - `Game::fallbackColor` is an `int` slot, `-1` when unresolved.

- [ ] **Step 1: Create the branch**

```bash
git switch -c feat/fallback-colors
```

- [ ] **Step 2: Write the failing core harness**

Create `/tmp/opencode/fallback-harness/main.cpp`:

```cpp
#include "Game.h"

#include <QColor>
#include <QJsonObject>
#include <cmath>
#include <cstdio>

static int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,         \
                         #condition);                                           \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

static qreal channel(qreal value)
{
    value /= 255.0;
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

static qreal whiteContrast(const QColor &color)
{
    const qreal luminance = 0.2126 * channel(color.red())
        + 0.7152 * channel(color.green()) + 0.0722 * channel(color.blue());
    return 1.05 / (luminance + 0.05);
}

int main()
{
    CHECK(gameFallbackColorCount() == 12);

    const QString name = QStringLiteral("Hades");
    const int slot = gameFallbackColorIndexForName(name);
    CHECK(slot >= 0 && slot < gameFallbackColorCount());
    CHECK(slot == gameFallbackColorIndexForName(name));
    CHECK(slot == gameFallbackColorIndexForName(QStringLiteral("  HADES  ")));
    CHECK(slot == gameFallbackColorIndexForName(QStringLiteral("hades")));

    for (int index = 0; index < gameFallbackColorCount(); ++index) {
        const QColor color = gameFallbackColor(index);
        CHECK(color.isValid());
        CHECK(whiteContrast(color) >= 4.5);
    }
    CHECK(gameFallbackColor(-1).isValid());
    CHECK(gameFallbackColor(gameFallbackColorCount()).isValid());

    Game game;
    game.name = QStringLiteral("Celeste");
    CHECK(game.fallbackColorIndex() == gameFallbackColorIndexForName(game.name));

    game.fallbackColor = 7;
    CHECK(game.fallbackColorIndex() == 7);

    game.fallbackColor = gameFallbackColorCount();
    CHECK(game.fallbackColorIndex() == gameFallbackColorIndexForName(game.name));

    game.fallbackColor = -5;
    CHECK(game.fallbackColorIndex() == gameFallbackColorIndexForName(game.name));

    // A new game serialises its derived slot even though the field is unset.
    QJsonObject fresh = game.toJson();
    CHECK(fresh.value(QStringLiteral("fallbackColor")).toInt(-1)
          == gameFallbackColorIndexForName(game.name));

    // A stored slot survives save, load and rename.
    game.fallbackColor = 7;
    QJsonObject saved = game.toJson();
    CHECK(saved.value(QStringLiteral("fallbackColor")).toInt(-1) == 7);
    Game loaded = Game::fromJson(saved);
    CHECK(loaded.fallbackColor == 7);
    loaded.name = QStringLiteral("Renamed");
    CHECK(loaded.fallbackColorIndex() == 7);

    // A pre-1.8 library has no key and derives the slot on load.
    QJsonObject legacy = saved;
    legacy.remove(QStringLiteral("fallbackColor"));
    Game migrated = Game::fromJson(legacy);
    CHECK(migrated.fallbackColor == gameFallbackColorIndexForName(migrated.name));

    // An empty name still resolves to a valid colour.
    Game blank;
    CHECK(blank.fallbackColorIndex() >= 0);
    CHECK(blank.fallbackColorIndex() < gameFallbackColorCount());
    CHECK(blank.toJson().value(QStringLiteral("fallbackColor")).toInt(-1) >= 0);

    if (failures == 0)
        std::printf("fallback colours: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
```

- [ ] **Step 3: Run the harness and confirm it fails**

```bash
cd /mnt/9f53752f-3b7c-4c29-808e-01dbec1e569e/Vanta
g++ -std=c++17 -fPIC -DQT_NO_CAST_FROM_ASCII -DQT_NO_CAST_TO_ASCII \
  -DQT_USE_QSTRINGBUILDER -Isrc -Isrc/core $(pkg-config --cflags Qt6Core Qt6Gui) \
  /tmp/opencode/fallback-harness/main.cpp src/core/Game.cpp src/core/Types.cpp \
  src/core/I18n.cpp $(pkg-config --libs Qt6Core Qt6Gui) \
  -o /tmp/opencode/fallback-harness/harness
```

Expected: compile error, `gameFallbackColorCount` was not declared.

- [ ] **Step 4: Implement the core API**

In `src/core/Game.h`, add `#include <QColor>` and, after `coverPath`:

```cpp
    // Palette slot for the tile shown when the game has no cover. -1 means the
    // slot has not been resolved yet; fallbackColorIndex() derives it from the
    // name. A stored slot is kept so renaming a game does not recolour it.
    int fallbackColor = -1;
```

Declare the method inside `Game`:

```cpp
    int fallbackColorIndex() const;
```

Declare the free functions next to `initialsForGame`:

```cpp
int gameFallbackColorCount();
int gameFallbackColorIndexForName(const QString &name);
QColor gameFallbackColor(int index);
```

In `src/core/Game.cpp`, add the palette and hash above `Game::create()`:

```cpp
namespace {

constexpr int kFallbackColorCount = 12;

// Append-only: a stored slot is an index into this table, so changing a value
// or reordering entries would recolour existing libraries. Every entry keeps at
// least 4.5:1 contrast against the white initials.
const QColor kFallbackPalette[kFallbackColorCount] = {
    QColor(QStringLiteral("#b91c1c")), QColor(QStringLiteral("#be185d")),
    QColor(QStringLiteral("#6d28d9")), QColor(QStringLiteral("#4338ca")),
    QColor(QStringLiteral("#1d4ed8")), QColor(QStringLiteral("#0e7490")),
    QColor(QStringLiteral("#0f766e")), QColor(QStringLiteral("#047857")),
    QColor(QStringLiteral("#4d7c0f")), QColor(QStringLiteral("#a16207")),
    QColor(QStringLiteral("#c2410c")), QColor(QStringLiteral("#78350f")),
};

} // namespace

int gameFallbackColorCount()
{
    return kFallbackColorCount;
}

int gameFallbackColorIndexForName(const QString &name)
{
    // FNV-1a over the folded UTF-8 bytes: stable across platforms and runs, and
    // insensitive to the case and surrounding whitespace a user might retype.
    const QByteArray bytes = name.trimmed().toCaseFolded().toUtf8();
    quint32 hash = 2166136261u;
    for (char byte : bytes) {
        hash ^= static_cast<quint8>(byte);
        hash *= 16777619u;
    }
    return static_cast<int>(hash % static_cast<quint32>(kFallbackColorCount));
}

QColor gameFallbackColor(int index)
{
    if (index < 0 || index >= kFallbackColorCount)
        index = 0;
    return kFallbackPalette[index];
}

int Game::fallbackColorIndex() const
{
    if (fallbackColor >= 0 && fallbackColor < gameFallbackColorCount())
        return fallbackColor;
    return gameFallbackColorIndexForName(name);
}
```

In `Game::toJson`, next to `coverPath`:

```cpp
    object.insert(QStringLiteral("fallbackColor"), fallbackColorIndex());
```

In `Game::fromJson`, after `coverPath`:

```cpp
    const int fallback = object.value(QStringLiteral("fallbackColor")).toInt(-1);
    game.fallbackColor = fallback >= 0 && fallback < gameFallbackColorCount()
        ? fallback : gameFallbackColorIndexForName(game.name);
```

- [ ] **Step 5: Run the harness and confirm it passes**

Run the command from Step 3, then:

```bash
/tmp/opencode/fallback-harness/harness
```

Expected: `fallback colours: all checks passed`, exit 0.

- [ ] **Step 6: Build the application**

```bash
cmake --build build -j"$(nproc)"
```

Expected: zero warnings, zero errors.

- [ ] **Step 7: Commit**

```bash
git add src/core/Game.h src/core/Game.cpp \
  docs/superpowers/specs/2026-12-01-fallback-colors-design.md \
  docs/superpowers/plans/2026-12-01-fallback-colors.md
git commit -m "feat: derive a stable fallback colour for each game"
```

---

### Task 2: Render placeholders with the game colour

**Files:**
- Modify: `src/ui/IconFactory.h:65-71`
- Modify: `src/ui/IconFactory.cpp:385-413,594-636`
- Modify: `src/ui/GameCard.cpp:248-260,334`
- Modify: `src/ui/GameSelectionBar.cpp:276-285`
- Modify: `src/ui/GameListView.cpp:132-133`
- Modify: `src/ui/GameDetailsDialog.cpp:107-110`

**Interfaces:**
- Consumes: `Game::fallbackColorIndex()`, `gameFallbackColor(int)` from Task 1.
- Produces:
  - `QPixmap Icons::placeholderCover(const QSize &size, const QString &initials, const QColor &baseColor);`
  - `QPixmap Icons::roundedCover(const QString &path, const QSize &size, const QString &initials, const QColor &baseColor, qreal radius = 8.0);`
  - `QIcon Icons::coverIcon(const QString &path, const QSize &size, const QString &initials, const QColor &baseColor);`

- [ ] **Step 1: Change the placeholder helpers to one base colour**

In `src/ui/IconFactory.h`, replace the `accentSoft`/`accent` parameter pairs with `const QColor &baseColor` in `roundedCover`, `placeholderCover` and `coverIcon`.

In `src/ui/IconFactory.cpp`, change `drawCoverPlaceholder` to take `const QColor &baseColor` and build the gradient and glow from it:

```cpp
    QLinearGradient gradient(rect.topLeft(), rect.bottomRight());
    gradient.setColorAt(0.0, baseColor.darker(115));
    gradient.setColorAt(0.58, baseColor);
    gradient.setColorAt(1.0, baseColor.darker(140));
    painter.fillRect(rect, gradient);

    painter.save();
    painter.setPen(Qt::NoPen);
    QColor glow = baseColor.lighter(150);
    glow.setAlpha(48);
```

Keep the second white ellipse and the white initials unchanged. Update `placeholderCover`, `roundedCover` and `coverIcon` to the new signatures and pass `baseColor` through.

- [ ] **Step 2: Update the four call sites**

`GameCard::updatePlaceholder` (remove the now-unused theme colour lookup there; `paintEvent` still uses `m_theme`):

```cpp
    m_placeholder = Icons::placeholderCover(pixels, initialsForGame(m_game.name),
                                            gameFallbackColor(m_game.fallbackColorIndex()));
```

`GameCard::paintEvent`'s last-resort fill:

```cpp
        painter.fillRect(cover, gameFallbackColor(m_game.fallbackColorIndex()));
```

In `GameSelectionBar::updateContent`, delete the unused `const ThemeColors colors` local and use:

```cpp
        cover = Icons::placeholderCover(pixels, initialsForGame(m_game.name),
                                        gameFallbackColor(m_game.fallbackColorIndex()));
```

In `GameListView`, keep the `colors` local (later rows use it) and change only the icon call:

```cpp
        nameItem->setIcon(Icons::coverIcon(game.coverPath, pixels, initialsForGame(game.name),
                                           gameFallbackColor(game.fallbackColorIndex())));
```

In `GameDetailsDialog::buildUi`, delete the unused `const ThemeColors colors` local and change only the cover call:

```cpp
    cover->setPixmap(Icons::roundedCover(m_game.coverPath, QSize(150, 200),
                                         initialsForGame(m_game.name),
                                         gameFallbackColor(m_game.fallbackColorIndex()), 13));
```

- [ ] **Step 3: Build and confirm zero warnings**

```bash
cmake --build build -j"$(nproc)"
```

Expected: success with no `warning:` lines. Every old `accentSoft`/`accent` argument is now a compile error if missed.

- [ ] **Step 4: Create a coverless test library**

```bash
mkdir -p /tmp/vanta-fallback/config/vanta /tmp/vanta-fallback/data /tmp/vanta-fallback/cache
cat > /tmp/vanta-fallback/config/vanta/library.json <<'JSON'
{"version":1,"games":[
 {"id":"fallback-1","name":"Hades"},
 {"id":"fallback-2","name":"Celeste"},
 {"id":"fallback-3","name":"Hollow Knight"},
 {"id":"fallback-4","name":"Disco Elysium","coverPath":"/tmp/vanta-fallback/missing.png"}
]}
JSON
printf '{"theme":"Dark","tutorialCompleted":true,"viewMode":"Grid"}' \
  > /tmp/vanta-fallback/config/vanta/settings.json
```

- [ ] **Step 5: Screenshot Dark and Light under Xvfb**

```bash
Xvfb :98 -screen 0 1600x900x24 &
XVFB_PID=$!
DISPLAY=:98 QT_QPA_PLATFORM=xcb \
  XDG_CONFIG_HOME=/tmp/vanta-fallback/config \
  XDG_DATA_HOME=/tmp/vanta-fallback/data \
  XDG_CACHE_HOME=/tmp/vanta-fallback/cache \
  ./build/vanta &
VANTA_PID=$!
sleep 4
DISPLAY=:98 import -window root /tmp/vanta-fallback/dark.png
kill "$VANTA_PID"
printf '{"theme":"Light","tutorialCompleted":true,"viewMode":"Grid"}' \
  > /tmp/vanta-fallback/config/vanta/settings.json
DISPLAY=:98 QT_QPA_PLATFORM=xcb \
  XDG_CONFIG_HOME=/tmp/vanta-fallback/config \
  XDG_DATA_HOME=/tmp/vanta-fallback/data \
  XDG_CACHE_HOME=/tmp/vanta-fallback/cache \
  ./build/vanta &
VANTA_PID=$!
sleep 4
DISPLAY=:98 import -window root /tmp/vanta-fallback/light.png
kill "$VANTA_PID"
kill "$XVFB_PID"
```

Open both PNGs with the image reader. Expected: four distinct tiles from the palette, white initials readable in both themes, and the game with the missing cover path using the same fallback path.

- [ ] **Step 6: Commit**

```bash
git add src/ui/IconFactory.h src/ui/IconFactory.cpp src/ui/GameCard.cpp \
  src/ui/GameSelectionBar.cpp src/ui/GameListView.cpp src/ui/GameDetailsDialog.cpp
git commit -m "feat: paint coverless game tiles in their fallback colour"
```

---

### Task 3: Full verification

**Files:** none modified.

- [ ] **Step 1: Clean rebuild**

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)" 2>&1 | tee /tmp/vanta-fallback/build.log
grep -c "warning:" /tmp/vanta-fallback/build.log || true
```

Expected: `0`.

- [ ] **Step 2: Run the core harness**

Run the compile command from Task 1 Step 3, then the harness. Expected: all checks passed.

- [ ] **Step 3: Smoke the application**

```bash
Xvfb :98 -screen 0 1600x900x24 &
XVFB_PID=$!
sleep 1
timeout 8 env DISPLAY=:98 QT_QPA_PLATFORM=xcb \
  XDG_CONFIG_HOME=/tmp/vanta-fallback/config \
  XDG_DATA_HOME=/tmp/vanta-fallback/data \
  XDG_CACHE_HOME=/tmp/vanta-fallback/cache ./build/vanta
STATUS=$?
kill "$XVFB_PID"
[ "$STATUS" -eq 124 ]
```

Expected: command succeeds (app was still alive at the timeout), no crash output.

- [ ] **Step 4: Check the no-stub rule**

```bash
grep -rn "TODO\|FIXME\|XXX" src || true
```

Expected: empty.

---

### Task 4: Release as 1.8.0

**Files:**
- Modify: `CMakeLists.txt:6`
- Modify: `src/Version.h:7`
- Modify: `website/index.html:65,245,295,301`

- [ ] **Step 1: Bump the version**

Set `VANTA_VERSION` to `1.8.0` in `CMakeLists.txt` and the `#define VANTA_VERSION` fallback in `src/Version.h`. Update every version site in `website/index.html`: the release pill, the release-table count/range (now 13 releases through `v1.8.0`), the "Get Vanta" heading and the Download button.

- [ ] **Step 2: Rebuild and confirm the binary reports the new version**

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/vanta --version
```

Expected: `Vanta 1.8.0`.

- [ ] **Step 3: Commit and open the pull request**

```bash
git add CMakeLists.txt src/Version.h website/index.html
git commit -m "chore: release 1.8.0"
git push -u origin feat/fallback-colors
gh pr create --title "feat: per-game fallback colours for coverless games" \
  --body "Coverless games now get a stable, name-derived tile colour that is stored in the library. Release 1.8.0."
gh pr comment --body "@coderabbitai review"
```

- [ ] **Step 4: Wait for CI and CodeRabbit**

```bash
gh pr checks --watch
```

Do not merge until the build is green and CodeRabbit has reviewed the final revision. If it raises valid findings, fix them, push, and post `@coderabbitai review` again.

- [ ] **Step 5: Merge**

```bash
gh pr merge --squash --delete-branch
git switch main
git pull
```

- [ ] **Step 6: Tag and publish**

```bash
git tag -a v1.8.0 -m "Vanta 1.8.0"
git push origin v1.8.0
gh run watch
gh release view v1.8.0 --json assets --jq '.assets[].name'
```

Expected: `.deb`, `.rpm`, `.pkg.tar.zst`, portable `.tar.gz` and `SHA256SUMS`.

- [ ] **Step 7: Update the AUR package**

```bash
git clone ssh://aur@aur.archlinux.org/vanta.git /tmp/opencode/vanta-aur
cd /tmp/opencode/vanta-aur
```

Set `pkgver=1.8.0` and `pkgrel=1`, refresh `sha256sums` from `https://github.com/ArthurSimin/Vanta/archive/refs/tags/v1.8.0.tar.gz`, run `makepkg --printsrcinfo > .SRCINFO`, build once with `makepkg -f`, then commit and push.

- [ ] **Step 8: Install and verify on the desktop**

```bash
pkexec /usr/bin/pacman -U /tmp/opencode/vanta-aur/vanta-1.8.0-1-x86_64.pkg.tar.zst
vanta --version
```

Expected: `Vanta 1.8.0`. Open the real library and confirm the coverless games show distinct, stable tiles.