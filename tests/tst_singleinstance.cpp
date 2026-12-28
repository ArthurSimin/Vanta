#include "SingleInstance.h"
#include "TestEnvironment.h"

#include <QSignalSpy>
#include <QThread>
#include <QtTest>

class SingleInstanceTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { m_env = std::make_unique<TestEnvironment>(); }

    void readsFileArguments()
    {
        const QStringList files = SingleInstance::filesFromArguments(
            {QStringLiteral("/a b.exe"), QStringLiteral("-x"), QStringLiteral("file:///c%20d.exe"),
             QStringLiteral("rel.exe"), QStringLiteral("/a b.exe"), QStringLiteral("--"),
             QStringLiteral("-dash.exe")});
        const QDir here = QDir::current();
        QCOMPARE(files, QStringList({QStringLiteral("/a b.exe"), QStringLiteral("/c d.exe"),
                                     here.filePath(QStringLiteral("rel.exe")),
                                     here.filePath(QStringLiteral("-dash.exe"))}));
    }

    void forwardsToTheOwner()
    {
        const QString key = QStringLiteral("/k/one");
        auto owner = std::make_unique<SingleInstance>(key);
        SingleInstance second(key);
        SingleInstance unrelated(QStringLiteral("/k/other"));
        QVERIFY(owner->claim());
        QVERIFY(!second.claim());
        QVERIFY(unrelated.claim());

        QSignalSpy spy(owner.get(), &SingleInstance::activated);
        bool delivered = false;
        // forward() blocks, so it needs a thread of its own as the second
        // process would have.
        std::unique_ptr<QThread> thread(QThread::create([&] {
            delivered = SingleInstance(key).forward({QStringLiteral("/z é.exe")}, QStringLiteral("token"));
        }));
        thread->start();
        QTRY_VERIFY(thread->isFinished());
        QVERIFY(delivered);
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toStringList(), QStringList({QStringLiteral("/z é.exe")}));

        owner.reset();
        QVERIFY(second.claim());
    }

private:
    std::unique_ptr<TestEnvironment> m_env;
};

QTEST_GUILESS_MAIN(SingleInstanceTest)
#include "tst_singleinstance.moc"
