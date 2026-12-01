#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

// Answers one question honestly: does umu's fix index carry an entry for this
// Steam app id? The answer is about the moment the check ran, so nothing is
// stored with the game.
class UmuFixLookup : public QObject
{
    Q_OBJECT

public:
    explicit UmuFixLookup(QObject *parent = nullptr);

    void check(const QString &appId);

signals:
    // `error` is empty when the index answered: `found` then means "entry" or
    // "no entry". A non-empty `error` means the check did not happen, which is
    // not the same as an absent entry and must not be reported as one.
    void finished(const QString &appId, bool found, const QString &error);

private:
    void finish(const QString &appId, bool found, const QString &error);

    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
};