#pragma once

#include <QString>

struct Game;

// Everything Vanta needs to know about umu-launcher, kept out of the launcher
// and the dialogs so the discovery rules live in one place.
namespace UmuLauncher
{
// Where Vanta keeps its own copy, under the XDG data directory.
QString managedRoot();
QString managedExecutable();
// A copy the user's distribution installed. It wins over Vanta's, because
// shadowing a package the user chose would make updates confusing.
QString systemExecutable();
QString executable();
bool isManaged();
// True when Vanta's own copy exists, even if a system umu-run currently wins.
// Settings needs this to offer removal of a copy that discovery no longer
// resolves to.
bool hasManagedCopy();

// The canonical form of a numeric Steam app id. Upstream names one fix file
// per id without leading zeros, so "022380" has to become "22380".
QString normalizeAppId(const QString &appId);

// The id umu uses for protonfixes: the game's real Steam app id when one is
// known, otherwise a slug, which umu treats as a non-Steam entry. A fake
// overlay id is not an identity: it names a different title, so using it would
// apply that title's fixes.
QString gameIdFor(const Game &game);
// The same rule applied to the id resolved for a single launch, which can
// differ from the stored one after live OnlineFix detection.
QString gameIdFor(const QString &realAppId, const QString &name, const QString &fallbackId);

// The id the fix index can answer for. Only a real Steam app id names a title
// there; a fake overlay id names a different game, so it is not used.
QString lookupAppIdFor(const Game &game);

// The Proton build directory umu needs, which is the one holding a
// toolmanifest.vdf. Empty when the command does not resolve to such a build.
QString protonDirectoryFor(const QString &protonCommand);

// The first line of `umu-run --version`, cached per path. Called from the
// editor only: building a launch plan must never spawn a process.
QString versionString(const QString &executable);
}