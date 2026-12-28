#include "QuickAdd.h"
#include "TestEnvironment.h"

#include <QtTest>

class QuickAddTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { m_env = std::make_unique<TestEnvironment>(); }

    void suggestsNames_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("name");
        const auto row = [](const char *path, const char *name) {
            QTest::newRow(path) << QString::fromUtf8(path) << QString::fromUtf8(name);
        };
        row("/data/lib/Hollow Knight/hollow_knight.exe", "Hollow Knight");
        row("/data/lib/The Witcher 3 Wild Hunt/bin/x64/witcher3.exe", "The Witcher 3 Wild Hunt");
        row("/data/lib/ELDEN RING/Game/start_protected_game.exe", "ELDEN RING");
        row("/data/lib/Foo Quest/Foo/Binaries/Win64/Foo-Win64-Shipping.exe", "Foo");
        row("/data/lib/Games/Cuphead.exe", "Cuphead");
        row("/data/lib/Games/game.exe", "game");
        row("/data/lib/My_Game v1.2.3/launcher.exe", "My Game");
        row("/data/lib/stuff/Fallout 4.exe", "Fallout 4");
    }
    void suggestsNames()
    {
        QFETCH(QString, path);
        QFETCH(QString, name);
        QCOMPARE(QuickAdd::suggestedName(path), name);
    }

    void picksNewestGeProton()
    {
        m_env->addProton(QStringLiteral("GE-Proton9-27"), "1 GE-Proton9-27");
        const QString newest = m_env->addProton(QStringLiteral("GE-Proton10-2"), "1 GE-Proton10-2");
        m_env->addProton(QStringLiteral("Proton 99"), "1 x");
        QCOMPARE(QuickAdd::automaticProtonPath({}), newest);
    }

    void usesConfiguredDefaults()
    {
        const QString older = m_env->addProton(QStringLiteral("GE-Proton9-27"), "1 GE-Proton9-27");
        const QString newer = m_env->addProton(QStringLiteral("GE-Proton10-2"), "1 GE-Proton10-2");
        const QString exe = m_env->write(QStringLiteral("lib/Neon Dash/game.exe"), "MZ");
        AppSettings settings;
        settings.defaultProtonPath = older;
        settings.defaultWineD3D = true;
        settings.defaultSteamOverlay = false;

        QuickAddResult result = QuickAdd::build(exe, settings);
        QVERIFY(result.ok());
        QCOMPARE(result.game.name, QStringLiteral("Neon Dash"));
        QCOMPARE(result.game.platform, Platform::Windows);
        QCOMPARE(result.game.runnerPath, older);
        QVERIFY(result.game.wineD3D);
        QVERIFY(!result.game.steamOverlay);
        QVERIFY(result.notes.isEmpty());

        // A removed default falls back, and says so.
        settings.defaultProtonPath = QStringLiteral("/gone/proton");
        result = QuickAdd::build(exe, settings);
        QVERIFY(result.ok());
        QCOMPARE(result.game.runnerPath, newer);
        QCOMPARE(result.notes.size(), 1);
    }

    void defaultProfileReplacesTheSingleDefaults()
    {
        const QString older = m_env->addProton(QStringLiteral("GE-Proton9-27"), "1 GE-Proton9-27");
        const QString newer = m_env->addProton(QStringLiteral("GE-Proton10-2"), "1 GE-Proton10-2");
        const QString exe = m_env->write(QStringLiteral("lib/A/a.exe"), "MZ");
        Game model = Game::create();
        model.runner = RunnerType::Proton;
        model.runnerPath = older;
        model.nativeWayland = true;
        model.mangoHudToggle = ToolToggle::AlwaysOn;
        model.environment.insert(QStringLiteral("DXVK_HUD"), QStringLiteral("fps"));

        AppSettings settings;
        settings.defaultWineD3D = true;
        settings.profiles = {ConfigProfile::fromGame(QStringLiteral("Handheld"), model)};
        settings.defaultProfile = QStringLiteral("Handheld");
        settings = AppSettings::fromJson(settings.toJson());
        QCOMPARE(settings.profiles.size(), 1);

        QuickAddResult result = QuickAdd::build(exe, settings);
        QVERIFY(result.ok());
        QCOMPARE(result.game.runnerPath, older);
        QVERIFY(result.game.nativeWayland);
        QVERIFY(!result.game.wineD3D);
        QCOMPARE(result.game.mangoHudToggle, ToolToggle::AlwaysOn);
        QCOMPARE(result.game.environment.value(QStringLiteral("DXVK_HUD")), QStringLiteral("fps"));

        // Applying to a game keeps the variables that game already had.
        Game other = Game::create();
        other.environment.insert(QStringLiteral("OWN"), QStringLiteral("1"));
        settings.profiles[0].runnerPath = QStringLiteral("/gone/proton");
        QStringList notes;
        QVERIFY(QuickAdd::applyProfile(other, settings.profiles.at(0), settings, nullptr, &notes));
        QCOMPARE(other.environment.size(), 2);
        QCOMPARE(other.runnerPath, newer);
        QCOMPARE(notes.size(), 1);

        // A default that names a removed profile is dropped when loading.
        settings.profiles.clear();
        QCOMPARE(AppSettings::fromJson(settings.toJson()).defaultProfile, QString());
    }

    void handlesNativeFiles()
    {
        const QString script = m_env->write(QStringLiteral("lib/Tool/tool.sh"), "#!/bin/sh\n", true);
        const QuickAddResult result = QuickAdd::build(script, {});
        QVERIFY(result.ok());
        QCOMPARE(result.game.runner, RunnerType::Native);

        QVERIFY(!QuickAdd::build(m_env->write(QStringLiteral("lib/Tool/notes.txt")), {}).ok());
        QVERIFY(!QuickAdd::build(m_env->path(QStringLiteral("lib/Tool")), {}).ok());
        QVERIFY(!QuickAdd::build(m_env->path(QStringLiteral("missing")), {}).ok());
    }

    void findsExistingEntryThroughLink()
    {
        Game game = Game::create();
        game.executable = m_env->write(QStringLiteral("lib/a.exe"), "MZ");
        const QString link = m_env->path(QStringLiteral("link.exe"));
        QVERIFY(QFile::link(game.executable, link));
        QCOMPARE(QuickAdd::existingGameId({game}, link), game.id);
        QVERIFY(QuickAdd::existingGameId({game}, m_env->write(QStringLiteral("lib/b.exe"))).isEmpty());
    }

private:
    std::unique_ptr<TestEnvironment> m_env;
};

QTEST_GUILESS_MAIN(QuickAddTest)
#include "tst_quickadd.moc"
