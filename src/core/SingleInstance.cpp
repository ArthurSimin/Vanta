#include "SingleInstance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>

namespace {
// Far more than any file selection needs; it only bounds a misbehaving client.
constexpr qint64 kMaxRequestBytes = 4 * 1024 * 1024;
const char kAcknowledged[] = "ok\n";
}

SingleInstance::SingleInstance(const QString &key, QObject *parent)
    : QObject(parent)
{
    const QByteArray digest =
        QCryptographicHash::hash(QDir::cleanPath(key).toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    QString directory = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (directory.isEmpty())
        directory = QDir::tempPath();
    m_socketPath = QDir(directory).filePath(QStringLiteral("vanta-%1.sock").arg(QString::fromLatin1(digest)));
    m_fallbackPath = QFileInfo(key).dir().filePath(QStringLiteral("instance.sock"));
}

SingleInstance::~SingleInstance()
{
    // Closing the server removes the socket file, so it has to happen while the
    // lock still keeps the next process from creating its own.
    delete m_server;
}

bool SingleInstance::claim()
{
    if (m_server)
        return true;
    // The lock decides ownership, not the socket: two starts at the same moment
    // would both find no socket. QLockFile notices a lock whose process died,
    // and the age limit is off because a long session is not a stale one.
    m_lock = std::make_unique<QLockFile>(m_socketPath + QStringLiteral(".lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0) && m_lock->error() != QLockFile::LockFailedError) {
        // The runtime directory is unusable, so the lock goes next to the
        // library it protects.
        m_socketPath = m_fallbackPath;
        m_lock = std::make_unique<QLockFile>(m_socketPath + QStringLiteral(".lock"));
        m_lock->setStaleLockTime(0);
        m_lock->tryLock(0);
    }
    if (!m_lock->isLocked()) {
        const bool heldElsewhere = m_lock->error() == QLockFile::LockFailedError;
        m_lock.reset();
        // Without write access to that folder either, no process can save the
        // library, so there is nothing a second window could overwrite.
        return !heldElsewhere;
    }

    // A crash leaves the socket file behind, and holding the lock proves that
    // nobody is listening on it.
    QLocalServer::removeServer(m_socketPath);
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &SingleInstance::acceptConnections);
    // The lock alone still keeps the library safe. Later starts then say that
    // Vanta is open instead of handing over their files.
    if (!m_server->listen(m_socketPath))
        qWarning("Vanta cannot receive files from later starts: %s", qPrintable(m_server->errorString()));
    return true;
}

bool SingleInstance::forward(const QStringList &files, const QString &activationToken, int timeoutMs) const
{
    QElapsedTimer timer;
    timer.start();
    const auto remaining = [&timer, timeoutMs] {
        return static_cast<int>(qMax<qint64>(0, timeoutMs - timer.elapsed()));
    };

    QLocalSocket socket;
    // The owner takes its lock a moment before it listens, so a refused
    // connection is retried instead of being read as "nobody is there".
    while (true) {
        socket.connectToServer(m_socketPath);
        if (socket.waitForConnected(remaining()))
            break;
        if (remaining() <= 0)
            return false;
        QThread::msleep(50);
    }

    QJsonObject request;
    request.insert(QStringLiteral("files"), QJsonArray::fromStringList(files));
    request.insert(QStringLiteral("activationToken"), activationToken);
    socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');

    while (!socket.canReadLine()) {
        if (remaining() <= 0 || !socket.waitForReadyRead(remaining()))
            return false;
    }
    return socket.readLine() == kAcknowledged;
}

QStringList SingleInstance::filesFromArguments(const QStringList &arguments)
{
    QStringList files;
    bool optionsEnded = false;
    for (const QString &argument : arguments) {
        if (argument.isEmpty())
            continue;
        if (!optionsEnded && argument.startsWith(QLatin1Char('-'))) {
            optionsEnded = argument == QStringLiteral("--");
            continue;
        }
        const QUrl url(argument);
        const QString path = url.isLocalFile() ? url.toLocalFile() : argument;
        const QString absolute = QFileInfo(path).absoluteFilePath();
        if (!files.contains(absolute))
            files.append(absolute);
    }
    return files;
}

void SingleInstance::acceptConnections()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { readRequest(socket); });
        // Data can arrive before the signal above is connected.
        readRequest(socket);
    }
}

void SingleInstance::readRequest(QLocalSocket *socket)
{
    if (!socket->canReadLine()) {
        if (socket->bytesAvailable() > kMaxRequestBytes)
            socket->abort();
        return;
    }
    const QJsonDocument document = QJsonDocument::fromJson(socket->readLine());
    if (!document.isObject()) {
        socket->abort();
        return;
    }
    // Confirmed before the signal: a receiver may open a dialog, and the other
    // process must not wait for the user to close it.
    socket->write(kAcknowledged);
    socket->flush();
    socket->disconnectFromServer();

    QStringList files;
    const QJsonArray entries = document.object().value(QStringLiteral("files")).toArray();
    for (const QJsonValue &entry : entries) {
        if (entry.isString())
            files.append(entry.toString());
    }
    emit activated(files, document.object().value(QStringLiteral("activationToken")).toString());
}
