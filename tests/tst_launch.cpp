#include "LaunchPlan.h"
#include "Launcher.h"
#include "SteamPrecondition.h"
#include "TestEnvironment.h"

#include <QtTest>

class LaunchTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { m_env = std::make_unique<TestEnvironment>(); }

    void readsRuntimeFromProtonBuild()
    {
        const auto runtime = [](const QString &proton) {
            return SteamIntegration::steamRuntimeAppIdForProton(proton);
        };
        QCOMPARE(runtime(m_env->addProton(QStringLiteral("A"), "1774238111 GE-Proton11-1", "4183110")),
                 QStringLiteral("4183110"));
        // Without a manifest the build name decides, never the timestamp.
        QCOMPARE(runtime(m_env->addProton(QStringLiteral("B"), "1774238111 GE-Proton10-34")),
                 QStringLiteral("1628350"));
        QCOMPARE(runtime(m_env->addProton(QStringLiteral("C"), "1650000000 proton-7.0-6")),
                 QStringLiteral("1391110"));
    }

    void customWineUsesItsOwnServer()
    {
        AppSettings settings;
        settings.customWinePath = m_env->write(QStringLiteral("wine/bin/wine"), "#!/bin/sh\n", true);
        const QString server = m_env->write(QStringLiteral("wine/bin/wineserver"), "#!/bin/sh\n", true);
        Game game = Game::create();
        game.runner = RunnerType::Wine;
        QCOMPARE(LaunchPlanBuilder::wineServerFor(game, settings, QString()), server);
    }

    // The kill timer of a stopped game must not reach the process that was
    // started for the same game right afterwards.
    void relaunchSurvivesStop()
    {
        Game game = Game::create();
        game.name = QStringLiteral("Sleeper");
        game.executable = m_env->write(QStringLiteral("g/run.sh"), "#!/bin/sh\nexec sleep 30\n", true);
        QString error;
        const LaunchPlan plan = LaunchPlanBuilder::build(game, {}, OnlineFixInfo(), false, false, &error);
        QVERIFY2(plan.isValid(), qPrintable(error));

        GameLauncher launcher;
        QVERIFY(launcher.launch(game, plan, &error));
        QTRY_VERIFY(launcher.isRunning(game.id));
        launcher.stopGame(game.id);
        QTRY_VERIFY(!launcher.isRunning(game.id));
        QTRY_VERIFY(!launcher.isShuttingDown(game.id));

        QVERIFY(launcher.launch(game, plan, &error));
        QTest::qWait(4000);
        QVERIFY(launcher.isRunning(game.id));
        launcher.stopGame(game.id);
        QTRY_VERIFY(!launcher.isRunning(game.id));
    }

private:
    std::unique_ptr<TestEnvironment> m_env;
};

QTEST_GUILESS_MAIN(LaunchTest)
#include "tst_launch.moc"
