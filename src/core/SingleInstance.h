#pragma once

#include "StartRequest.h"

#include <QObject>
#include <QString>

#include <memory>

class QLocalServer;
class QLocalSocket;
class QLockFile;

// Keeps one Vanta per configuration directory. Two processes would each hold
// the library in memory and overwrite the other's library.json, so a second
// start hands its request to the window that is already open and exits.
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
    // Hands a request to the owner. False when it did not confirm in time.
    bool forward(const StartRequest &request, int timeoutMs = 4000) const;

signals:
    // Another start was redirected here. An empty request means the user only
    // opened Vanta again, so the window should come forward.
    void activated(const StartRequest &request);

private:
    void acceptConnections();
    void readRequest(QLocalSocket *socket);

    QString m_socketPath;
    // Beside the library, for when the runtime directory cannot be used.
    QString m_fallbackPath;
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer *m_server = nullptr;
};
