#include "Library.h"
#include "TestEnvironment.h"

#include <QSignalSpy>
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

private:
    std::unique_ptr<TestEnvironment> m_env;
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "tst_library.moc"
