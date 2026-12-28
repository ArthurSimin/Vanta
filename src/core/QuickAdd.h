#pragma once

#include "Game.h"

#include <QList>
#include <QString>
#include <QStringList>

// Builds a library entry from nothing but an executable, using the defaults the
// user chose in Settings. Nothing is written here: the caller decides whether
// the result joins the library.
struct QuickAddResult
{
    Game game;
    // Set when no entry could be built. The game is unusable in that case.
    QString error;
    // Things the user should know about an entry that was still built, such as a
    // default Proton build that is no longer installed.
    QStringList notes;

    bool ok() const { return error.isEmpty(); }
};

class QuickAdd
{
public:
    static QuickAddResult build(const QString &path, const AppSettings &settings);

    // True for a file that needs Wine or Proton: a PE image, or anything named
    // .exe, which is what the launch plan refuses to start natively.
    static bool needsWindowsRunner(const QString &path);

    // Applies the default Windows runner and its options to a game. Returns
    // false, with a reason, when the chosen runner has no usable build.
    static bool applyWindowsDefaults(Game &game, const AppSettings &settings,
                                     QString *error = nullptr, QStringList *notes = nullptr);

    // Puts a profile on a game. A build that is no longer installed is replaced
    // the way the defaults above replace theirs.
    static bool applyProfile(Game &game, const ConfigProfile &profile, const AppSettings &settings,
                             QString *error = nullptr, QStringList *notes = nullptr);

    // The Proton build used when Settings leaves the choice to Vanta: the
    // newest GE-Proton, otherwise the newest other build. Empty without Proton.
    static QString automaticProtonPath(const AppSettings &settings);

    // A readable title for an executable. Engines ship names such as
    // "Game.exe" or "Foo-Win64-Shipping.exe", so the folder is consulted when
    // the file name says little.
    static QString suggestedName(const QString &executable);

    // The id of the entry that already launches this file, or an empty string.
    static QString existingGameId(const QList<Game> &games, const QString &executable);
};
