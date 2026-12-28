#pragma once

#include "Game.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>

// One file with the games, the settings and the cover images. It never holds
// game files, prefixes or the SteamGridDB key, so it can be moved to another
// computer or shared without giving the key away.
struct LibraryBackupContents
{
    struct Cover
    {
        QString extension;
        QByteArray data;
    };

    QList<Game> games;
    AppSettings settings;
    QHash<QString, Cover> covers;
    QDateTime createdAt;
};

class LibraryBackup
{
public:
    static QString suggestedFileName();
    static QString fileFilter();

    static bool write(const QString &path, const QList<Game> &games, const AppSettings &settings,
                      QString *error = nullptr);
    // Reads and checks the whole file. Nothing on disk is changed.
    static bool read(const QString &path, LibraryBackupContents *contents, QString *error = nullptr);

    // Puts the cover images in place and points the games at them. A cover that
    // still exists where the game expects it is left as it is.
    static void restoreCovers(LibraryBackupContents &contents);

    // Where Vanta keeps the copy it makes of the current library before a
    // restore replaces it.
    static QString safetyCopyPath(const QString &configDirectory);
};
