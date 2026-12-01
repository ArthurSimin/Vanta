# Per-game fallback colours for coverless games

Date: 2026-12-01
Status: approved

## Problem

Every game without a banner is drawn with the same purple gradient tile and its
initials. A library of copied or manually added games therefore reads as a wall
of identical cards, and the tile carries no information about which game it is.
The colour is not stored: `Icons::placeholderCover` derives it from the current
theme every time it paints.

## Approaches

1. **Fixed palette plus a stored slot.** A hash of the name selects one entry
   from a small curated palette; the slot is written to `library.json` the first
   time the game is saved. Predictable in every theme, stable across renames,
   additive to the schema. Chosen.
2. **A unique hue per game.** Hash the name to a hue and build the colour in
   HSL, storing the hue. Every game gets its own shade, but near-identical
   neighbours look accidental and contrast has to be tuned per theme. Rejected
   as more code for a less consistent result.
3. **Derive on every paint, store nothing.** The smallest change, but renaming a
   game would recolour it and the request was explicitly that the colour be
   saved. Rejected.

## Design

### Palette and hash

`Game.h`/`Game.cpp` gain a fixed twelve-slot palette, in the same place as
`initialsForGame`:

| Slot | Colour | Slot | Colour |
|------|--------|------|--------|
| 0 | `#b91c1c` red | 6 | `#0f766e` teal |
| 1 | `#be185d` pink | 7 | `#047857` green |
| 2 | `#6d28d9` purple | 8 | `#4d7c0f` lime |
| 3 | `#4338ca` indigo | 9 | `#a16207` yellow |
| 4 | `#1d4ed8` blue | 10 | `#c2410c` orange |
| 5 | `#0e7490` cyan | 11 | `#78350f` brown |

Every slot has at least 4.9:1 contrast against white, so the white initials stay
readable in Light, Dark and system-colours themes. The palette is independent of
`ThemeColors`: a game should keep its identity when the user changes theme.

The slot comes from an FNV-1a 32-bit hash of the name's UTF-8 bytes after
trimming and case folding, modulo twelve. The hash is pure and deterministic, so
two machines with the same library show the same tile even before the slot is
written.

### Persistence

`Game` gains `int fallbackColor = -1`. `toJson` writes the stored slot, or the
name-derived slot when the field is unset; `fromJson` reads the stored slot and
falls back to the name hash when the key is missing or out of range. The key is
additive: an existing `library.json` loads unchanged, and the derived value is
persisted on the next save. No schema bump or migration is needed.

Once written, the stored slot wins. Renaming a game therefore keeps its colour
instead of shuffling the library. The slot is an index into the palette, so the
palette is append-only: changing a colour in place would recolour existing
libraries, and reordering the table would remap every game.

The exported `Game::fallbackColorIndex()` resolves a valid stored slot, or the
name hash when the field is unset, so callers never handle `-1`.

### Rendering

`Icons::placeholderCover`, `roundedCover`, `coverIcon` and the internal
`drawCoverPlaceholder` take one base colour instead of `accentSoft`/`accent`,
and build the existing gradient and glow from it. All four call sites pass
`gameFallbackColor(game.fallbackColorIndex())`:

- `GameCard`, the grid tile;
- `GameSelectionBar`, the detail strip thumbnail;
- `GameListView`, the row icon;
- `GameDetailsDialog`, the hero thumbnail.

Games with a real cover are untouched. A stored cover path whose file has gone
missing already falls through to the placeholder and will now use its game
colour. `GameCard`'s last-resort `fillRect` also uses the game colour instead of
`accentSoft`.

## Goals

- Games without banners are distinguishable at a glance in the grid and list.
- The colour is derived from the name and never changes on reload or relaunch.
- The same palette works in every theme without per-theme colour logic.

## Non-goals

- No user-facing colour picker or "shuffle" action in this release.
- No change to cover fetching, storage or the cover picker.
- No attempt to make the colour match a game's brand or artwork.

## Verification

- A core harness checks hash determinism, case/whitespace folding, all slots
  producing a valid colour, JSON round-trip, missing-key derivation, and a
  stored slot surviving a rename.
- A clean Release build with zero warnings, the existing harness suite, and an
  Xvfb run with several coverless games in Light and Dark themes.
- Release classification: a new user-visible feature, so **1.8.0**.