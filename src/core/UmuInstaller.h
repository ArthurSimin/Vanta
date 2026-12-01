#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QTemporaryDir;

// Installs umu-launcher from its official zipapp release. The zipapp needs
// nothing but the system python3, so this works on every distribution without
// root and without shadowing a copy the user's package manager installed.
class UmuInstaller : public QObject
{
    Q_OBJECT

public:
    explicit UmuInstaller(QObject *parent = nullptr);
    ~UmuInstaller() override;

    bool busy() const { return m_operation != Operation::None; }

    void install();
    void remove();
    // Stops an install in flight. Nothing has been written to the managed
    // folder before the last step, so cancelling leaves no partial copy behind.
    void cancel();

signals:
    void busyChanged(bool busy);
    void progress(const QString &message);
    void finished(const QString &message);
    void failed(const QString &message);

private:
    enum class Operation { None, FetchingRelease, Downloading, Extracting, Verifying, Removing };

    void beginOperation(Operation operation, const QString &message);
    void failOperation(const QString &message);
    void completeOperation(const QString &message);
    void resetOperation();

    void handleReleaseReply(QNetworkReply *reply);
    void handleDownloadFinished(QNetworkReply *reply);
    void beginExtraction();
    void beginExtractionStage(const QString &tar);
    bool validateArchive(const QStringList &listing, QString *error);
    void beginVerification();
    bool commit(const QString &stagedExecutable, QString *error);

    Operation m_operation = Operation::None;
    QNetworkAccessManager *m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    QPointer<QProcess> m_process;
    std::unique_ptr<QTemporaryDir> m_temporaryDir;
    QString m_archivePath;
    QString m_version;
    bool m_writeFailed = false;
    QString m_writeError;
    qint64 m_downloadedBytes = 0;
};