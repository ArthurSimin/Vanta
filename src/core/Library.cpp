#include "Library.h"

#include "I18n.h"

#include <algorithm>

namespace {

// Freeze the tile colour as the game enters the library. The library keeps its
// games in memory for the whole session, so resolving the slot only on save
// would leave this copy unset and a later rename would pick a different slot
// than the one already written to disk.
Game withResolvedFallbackColor(Game game)
{
    game.fallbackColor = game.fallbackColorIndex();
    return game;
}

} // namespace

GameLibrary::GameLibrary(Storage &storage, QObject *parent)
    : QObject(parent)
    , m_storage(storage)
{
    m_games = m_storage.loadLibrary(&m_loadWarnings);
    m_settings = m_storage.loadSettings(&m_loadWarnings);
}

Game GameLibrary::gameById(const QString &id, bool *found) const
{
    if (found)
        *found = false;
    for (const Game &game : m_games) {
        if (game.id == id) {
            if (found)
                *found = true;
            return game;
        }
    }
    return {};
}

int GameLibrary::indexOf(const QString &id) const
{
    for (int index = 0; index < m_games.size(); ++index) {
        if (m_games.at(index).id == id)
            return index;
    }
    return -1;
}

bool GameLibrary::hasGame(const QString &id) const
{
    return indexOf(id) >= 0;
}

bool GameLibrary::addGame(const Game &game)
{
    if (game.id.isEmpty() || hasGame(game.id))
        return false;
    m_games.append(withResolvedFallbackColor(game));
    QString error;
    if (!saveLibrary(&error)) {
        m_games.removeLast();
        emit saveError(error);
        return false;
    }
    emit gamesChanged();
    emit gameChanged(game.id);
    return true;
}

int GameLibrary::addGames(const QList<Game> &newGames)
{
    QList<Game> appended;
    for (const Game &game : newGames) {
        if (game.id.isEmpty() || hasGame(game.id))
            continue;
        // hasGame() only sees the library, so a duplicate id inside the incoming
        // batch would otherwise be added twice.
        bool alreadyStaged = false;
        for (const Game &staged : appended) {
            if (staged.id == game.id) {
                alreadyStaged = true;
                break;
            }
        }
        if (alreadyStaged)
            continue;
        appended.append(withResolvedFallbackColor(game));
    }
    if (appended.isEmpty())
        return 0;

    m_games.append(appended);
    QString error;
    if (!saveLibrary(&error)) {
        // Without the rollback the caller would report success and the entries
        // would vanish at the next start, because nothing on disk changed.
        for (int index = 0; index < appended.size(); ++index)
            m_games.removeLast();
        emit saveError(error);
        return 0;
    }
    emit gamesChanged();
    return appended.size();
}

bool GameLibrary::updateGame(const Game &game)
{
    const int index = indexOf(game.id);
    if (index < 0)
        return false;
    const Game previous = m_games.at(index);
    Game updated = withResolvedFallbackColor(game);
    updated.modifiedAt = QDateTime::currentDateTime();
    m_games[index] = updated;
    QString error;
    if (!saveLibrary(&error)) {
        m_games[index] = previous;
        emit saveError(error);
        return false;
    }
    emit gameChanged(game.id);
    emit gamesChanged();
    return true;
}

bool GameLibrary::removeGame(const QString &id)
{
    const int index = indexOf(id);
    if (index < 0)
        return false;
    const Game removed = m_games.takeAt(index);
    QString error;
    if (!saveLibrary(&error)) {
        m_games.insert(index, removed);
        emit saveError(error);
        return false;
    }
    emit gamesChanged();
    return true;
}

bool GameLibrary::updateSettings(const AppSettings &settings)
{
    const AppSettings previous = m_settings;
    m_settings = settings;
    QString error;
    if (!saveSettings(&error)) {
        m_settings = previous;
        emit saveError(error);
        return false;
    }
    emit settingsChanged();
    return true;
}

bool GameLibrary::replaceAll(const QList<Game> &games, const AppSettings &settings)
{
    const QList<Game> previousGames = m_games;
    const AppSettings previousSettings = m_settings;
    m_games.clear();
    for (const Game &game : games)
        m_games.append(withResolvedFallbackColor(game));
    m_settings = settings;
    QString error;
    if (!saveLibrary(&error) || !saveSettings(&error)) {
        m_games = previousGames;
        m_settings = previousSettings;
        // The library may already hold the new games when the settings failed.
        // The first error is the one worth reporting.
        QString ignored;
        saveLibrary(&ignored);
        emit saveError(error);
        return false;
    }
    emit settingsChanged();
    emit gamesChanged();
    return true;
}

bool GameLibrary::saveLibrary(QString *error) const
{
    if (m_storage.saveLibrary(m_games, error))
        return true;
    if (error->isEmpty())
        *error = Vanta::tr("Could not save the game library.");
    return false;
}

bool GameLibrary::saveSettings(QString *error) const
{
    if (m_storage.saveSettings(m_settings, error))
        return true;
    if (error->isEmpty())
        *error = Vanta::tr("Could not save settings.");
    return false;
}
