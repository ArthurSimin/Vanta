#include "Library.h"
#include "LibraryBackup.h"
#include "TestEnvironment.h"

#include <QtTest>

class LibraryTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { m_env = std::make_unique<TestEnvironment>(); }

    void savesAndReloads()
    {
        Storage storage;
        Game game = Game::create();
        game.name = QStringLiteral("Ünïcode");
        game.executable = QStringLiteral("/g/a.exe");
        game.runner = RunnerType::Proton;
        game.platform = Platform::Windows;
        game.environment.insert(QStringLiteral("KEY"), QStringLiteral("value"));
        game.playtimeSeconds = 4000;
        {
            GameLibrary library(storage);
            QVERIFY(library.addGame(game));
            QVERIFY(!library.addGame(game));
        }
        const GameLibrary reloaded(storage);
        QCOMPARE(reloaded.games().size(), 1);
        const Game stored = reloaded.games().constFirst();
        QCOMPARE(stored.id, game.id);
        QCOMPARE(stored.name, game.name);
        QCOMPARE(stored.runner, RunnerType::Proton);
        QCOMPARE(stored.environment, game.environment);
        QCOMPARE(stored.playtimeSeconds, game.playtimeSeconds);
    }

    void rejectsDuplicateIdsInOneBatch()
    {
        Storage storage;
        GameLibrary library(storage);
        Game game = Game::create();
        game.name = QStringLiteral("One");
        QCOMPARE(library.addGames({game, game}), 1);
    }

    void keepsCorruptLibraryAside()
    {
        Storage storage;
        m_env->write(QStringLiteral("config/vanta/library.json"), "{ broken");
        GameLibrary library(storage);
        QVERIFY(library.games().isEmpty());
        QCOMPARE(library.loadWarnings().size(), 1);
        const QStringList kept = QDir(storage.configDirectory())
                                     .entryList({QStringLiteral("library.json.corrupt-*")}, QDir::Files);
        QCOMPARE(kept.size(), 1);
    }

    void categoriesKeepOneSpelling()
    {
        const QStringList known = {QStringLiteral("Co-op")};
        QCOMPARE(categoriesFromText(QStringLiteral(" RPG,, co-op ,rpg,  Long   name "), known),
                 QStringList({QStringLiteral("RPG"), QStringLiteral("Co-op"), QStringLiteral("Long name")}));

        Game first = Game::create();
        first.categories = QStringList{QStringLiteral("RPG"), QStringLiteral("Action")};
        Game second = Game::create();
        second.categories = QStringList{QStringLiteral("rpg")};
        QCOMPARE(categoriesInUse({first, second}),
                 QStringList({QStringLiteral("Action"), QStringLiteral("RPG")}));
        QCOMPARE(Game::fromJson(first.toJson()).categories, first.categories);
    }

    void settingsRoundTrip()
    {
        AppSettings settings;
        settings.defaultWindowsRunner = RunnerType::Wine;
        settings.defaultWinePath = QStringLiteral("/opt/wine/bin/wine");
        settings.defaultSteamOverlay = false;
        settings.hiddenRunners = {QStringLiteral("Native")};
        const AppSettings copy = AppSettings::fromJson(settings.toJson());
        QCOMPARE(copy.toJson(), settings.toJson());
        QCOMPARE(copy.defaultWindowsRunner, RunnerType::Wine);
    }

    void backupRoundTrip()
    {
        Storage storage;
        GameLibrary library(storage);
        Game game = Game::create();
        game.name = QStringLiteral("With cover");
        game.coverPath = m_env->write(QStringLiteral("elsewhere/cover.png"), "image bytes");
        QVERIFY(library.addGame(game));
        AppSettings settings;
        settings.steamGridDbApiKey = QStringLiteral("secret-key");
        settings.scanDepth = 5;

        const QString path = m_env->path(QStringLiteral("saved.vantabackup"));
        QString error;
        QVERIFY2(LibraryBackup::write(path, library.games(), settings, &error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("secret-key"));

        // As on another computer, where the cover does not exist.
        QVERIFY(QFile::remove(game.coverPath));
        LibraryBackupContents contents;
        QVERIFY2(LibraryBackup::read(path, &contents, &error), qPrintable(error));
        LibraryBackup::restoreCovers(contents);
        QCOMPARE(contents.settings.scanDepth, 5);
        QVERIFY(library.replaceAll(contents.games, contents.settings));

        const GameLibrary reloaded(storage);
        QCOMPARE(reloaded.games().size(), 1);
        QFile cover(reloaded.games().constFirst().coverPath);
        QVERIFY(cover.open(QIODevice::ReadOnly));
        QCOMPARE(cover.readAll(), QByteArray("image bytes"));
        QCOMPARE(reloaded.settings().scanDepth, 5);
    }

    void refusesOtherFilesAsBackup()
    {
        LibraryBackupContents contents;
        QString error;
        const QString other = m_env->write(QStringLiteral("other.json"), "{\"games\": []}");
        QVERIFY(!LibraryBackup::read(other, &contents, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QFileInfo::exists(other));
        const QString newer = m_env->write(
            QStringLiteral("newer"),
            "{\"format\":\"vanta-library-backup\",\"version\":99,\"games\":[],\"settings\":{}}");
        QVERIFY(!LibraryBackup::read(newer, &contents, &error));
    }

    void rollsBackBeforeReportingAFailedSave()
    {
        Storage storage;
        GameLibrary library(storage);
        Game failed = Game::create();
        failed.name = QStringLiteral("Failed");
        Game late = Game::create();
        late.name = QStringLiteral("Late");
        QVERIFY(QDir().mkpath(storage.libraryPath() + QStringLiteral("/x")));
        // The window shows a dialog here, during which another start can add a
        // game once the disk is writable again.
        connect(&library, &GameLibrary::saveError, this, [&] {
            QVERIFY(QDir(storage.libraryPath()).removeRecursively());
            QVERIFY(library.addGame(late));
        });
        QVERIFY(!library.addGame(failed));
        QCOMPARE(library.games().size(), 1);
        QCOMPARE(library.games().constFirst().name, QStringLiteral("Late"));
        QCOMPARE(storage.loadLibrary().size(), 1);
    }

    void failedReplaceKeepsTheLibrary()
    {
        Storage storage;
        GameLibrary library(storage);
        Game game = Game::create();
        game.name = QStringLiteral("Keep me");
        QVERIFY(library.addGame(game));
        // A folder in place of settings.json makes the second write fail.
        QFile::remove(storage.settingsPath());
        QVERIFY(QDir().mkpath(storage.settingsPath() + QStringLiteral("/x")));
        QVERIFY(!library.replaceAll({}, {}));
        QCOMPARE(library.games().size(), 1);
        QCOMPARE(storage.loadLibrary().size(), 1);
    }

private:
    std::unique_ptr<TestEnvironment> m_env;
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "tst_library.moc"
