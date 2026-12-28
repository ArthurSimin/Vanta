#include "SingleInstance.h"
#include "TestEnvironment.h"

#include <QThread>
#include <QtTest>

class SingleInstanceTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { m_env = std::make_unique<TestEnvironment>(); }

    void readsFileArguments()
    {
        const StartRequest request = StartRequest::fromArguments(
            {QStringLiteral("/a b.exe"), QStringLiteral("-x"), QStringLiteral("--launch"),
             QStringLiteral("some-id"), QStringLiteral("file:///c%20d.exe"),
             QStringLiteral("rel.exe"), QStringLiteral("/a b.exe"), QStringLiteral("--"),
             QStringLiteral("-dash.exe")});
        const QDir here = QDir::current();
        QCOMPARE(request.launchGameId, QStringLiteral("some-id"));
        QCOMPARE(StartRequest::fromArguments({QStringLiteral("--launch=x")}).launchGameId, QStringLiteral("x"));
        QCOMPARE(StartRequest::fromArguments({QStringLiteral("--launch")}).launchGameId, QString());
        QVERIFY(!request.bigPicture);
        QVERIFY(StartRequest::fromArguments({QStringLiteral("--big-picture")}).bigPicture);
        QCOMPARE(request.files, QStringList({QStringLiteral("/a b.exe"), QStringLiteral("/c d.exe"),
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

        QList<StartRequest> received;
        connect(owner.get(), &SingleInstance::activated, this,
                [&received](const StartRequest &request) { received.append(request); });
        bool delivered = false;
        // forward() blocks, so it needs a thread of its own as the second
        // process would have.
        std::unique_ptr<QThread> thread(QThread::create([&] {
            StartRequest request;
            request.files = QStringList{QStringLiteral("/z é.exe")};
            request.launchGameId = QStringLiteral("id");
            request.bigPicture = true;
            request.activationToken = QStringLiteral("token");
            delivered = SingleInstance(key).forward(request);
        }));
        thread->start();
        QTRY_VERIFY(thread->isFinished());
        QVERIFY(delivered);
        QCOMPARE(received.size(), 1);
        QCOMPARE(received.at(0).files, QStringList({QStringLiteral("/z é.exe")}));
        QCOMPARE(received.at(0).launchGameId, QStringLiteral("id"));
        QVERIFY(received.at(0).bigPicture);
        QCOMPARE(received.at(0).activationToken, QStringLiteral("token"));

        owner.reset();
        QVERIFY(second.claim());
    }

private:
    std::unique_ptr<TestEnvironment> m_env;
};

QTEST_GUILESS_MAIN(SingleInstanceTest)
#include "tst_singleinstance.moc"
