#pragma once

#include "Game.h"

#include <QString>

// Freedesktop entries that start one library game through Vanta. Every file
// carries the game's id, and only a file with a matching id is ever replaced or
// removed, so a launcher made by someone else is left alone.
class DesktopShortcut
{
public:
    enum class Location {
        ApplicationMenu,
        Desktop
    };

    // Writes the entry, replacing the one Vanta made earlier for this game.
    // Returns its path, or an empty string with a reason.
    static QString create(const Game &game, Location location, QString *error = nullptr);
    // Removes what create() wrote for this game. Returns the number of entries.
    static int removeAll(const QString &gameId);

    static QString contents(const Game &game, const QString &program, const QString &icon);

private:
    static QString directory(Location location);
    static QString existingEntry(Location location, const QString &gameId);
    static QString iconPath(const QString &gameId);
    static QString writeIcon(const Game &game);
};
