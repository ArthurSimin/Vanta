#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QLocalServer;
class QLocalSocket;
class QLockFile;

// Keeps one Vanta per configuration directory. Two processes would each hold
// the library in memory and overwrite the other's library.json, so a second
// start hands its files to the window that is already open and exits.
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    // The key identifies what must not be shared; the configuration directory
    // is used so a test run with redirected XDG directories stays separate.
    explicit SingleInstance(const QString &key, QObject *parent = nullptr);
    ~SingleInstance() override;

    // True when this process owns the instance and now listens for others.
    bool claim();
    // Hands files to the owner. False when the owner did not confirm in time.
    bool forward(const QStringList &files, const QString &activationToken, int timeoutMs = 4000) const;

    // Turns command line arguments into absolute local paths, relative to this
    // process's working directory, which the owner does not share.
    static QStringList filesFromArguments(const QStringList &arguments);

signals:
    // Another start was redirected here. The list is empty when the user only
    // opened Vanta again, which means "show the window".
    void activated(const QStringList &files, const QString &activationToken);

private:
    void acceptConnections();
    void readRequest(QLocalSocket *socket);

    QString m_socketPath;
    // Beside the library, for when the runtime directory cannot be used.
    QString m_fallbackPath;
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer *m_server = nullptr;
};
