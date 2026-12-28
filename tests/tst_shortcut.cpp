#include "DesktopShortcut.h"
#include "TestEnvironment.h"

#include <QImage>
#include <QStandardPaths>
#include <QtTest>

class ShortcutTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_env = std::make_unique<TestEnvironment>();
        m_game = Game::create();
        m_game.name = QStringLiteral("Portal/2");
    }

    void escapesTheCommand()
    {
        const QString text = DesktopShortcut::contents(m_game, QStringLiteral("/my \"$dir\"/100%/vanta"),
                                                       QStringLiteral("vanta"));
        QVERIFY(text.contains(QStringLiteral("Exec=\"/my \\\\\"\\\\$dir\\\\\"/100%%/vanta\" --launch \"")
                              + m_game.id + QLatin1Char('"')));
        // A line break in a name must not add a key of its own.
        m_game.name = QStringLiteral("A\nExec=evil");
        QCOMPARE(DesktopShortcut::contents(m_game, QStringLiteral("vanta"), QStringLiteral("vanta"))
                     .count(QStringLiteral("\nExec=")), 1);
    }

    void replacesOnlyItsOwnEntry()
    {
        const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        QDir().mkpath(desktop);
        QFile foreign(QDir(desktop).filePath(QStringLiteral("Portal-2.desktop")));
        QVERIFY(foreign.open(QIODevice::WriteOnly));
        foreign.write("[Desktop Entry]\nName=Mine\n");
        foreign.close();

        const QString first = DesktopShortcut::create(m_game, DesktopShortcut::Location::Desktop);
        QVERIFY(!first.isEmpty());
        QVERIFY(first != foreign.fileName());
        QVERIFY(QFileInfo(first).isExecutable());
        QCOMPARE(DesktopShortcut::create(m_game, DesktopShortcut::Location::Desktop), first);
        QVERIFY(!DesktopShortcut::create(m_game, DesktopShortcut::Location::ApplicationMenu).isEmpty());

        QCOMPARE(DesktopShortcut::removeAll(m_game.id), 2);
        QVERIFY(!QFileInfo::exists(first));
        QVERIFY(foreign.exists());
    }

    void cutsASquareIcon()
    {
        QImage cover(60, 90, QImage::Format_RGB32);
        cover.fill(Qt::red);
        m_game.coverPath = m_env->path(QStringLiteral("cover.png"));
        QVERIFY(cover.save(m_game.coverPath));
        const QString path = DesktopShortcut::create(m_game, DesktopShortcut::Location::ApplicationMenu);
        const QString icon = m_env->path(QStringLiteral("data/vanta/icons/%1.png").arg(m_game.id));
        QCOMPARE(QImage(icon).size(), QSize(256, 256));
        QFile entry(path);
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(entry.readAll()).contains(QStringLiteral("Icon=") + icon));
    }

private:
    std::unique_ptr<TestEnvironment> m_env;
    Game m_game;
};

QTEST_GUILESS_MAIN(ShortcutTest)
#include "tst_shortcut.moc"
