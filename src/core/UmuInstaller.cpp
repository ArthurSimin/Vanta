#include "UmuInstaller.h"

#include "I18n.h"
#include "UmuLauncher.h"
#include "Version.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

namespace {
const QString kReleaseUrl = QStringLiteral(
    "https://api.github.com/repos/Open-Wine-Components/umu-launcher/releases/latest");

// The zipapp is a few megabytes. A body far beyond that is not the release
// asset, and refusing it keeps a bad response from filling the disk.
constexpr qint64 kMaxArchiveBytes = 256LL * 1024 * 1024;

// The zipapp archive carries the entry point Vanta runs. It is the only asset
// that works on every distribution, because it does not depend on a package
// built for one.
QString zipappAssetName(const QJsonArray &assets)
{
    for (const QJsonValue &value : assets) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        if (name.endsWith(QStringLiteral("-zipapp.tar")))
            return name;
    }
    return {};
}

QString zipappAssetUrl(const QJsonArray &assets, const QString &name)
{
    for (const QJsonValue &value : assets) {
        const QJsonObject asset = value.toObject();
        if (asset.value(QStringLiteral("name")).toString() == name)
            return asset.value(QStringLiteral("browser_download_url")).toString();
    }
    return {};
}
} // namespace

UmuInstaller::UmuInstaller(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

UmuInstaller::~UmuInstaller() = default;

void UmuInstaller::install()
{
    if (busy())
        return;

    beginOperation(Operation::FetchingRelease, Vanta::tr("Checking GitHub for the latest umu-launcher release…"));

    QNetworkRequest request{QUrl(kReleaseUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Vanta/%1").arg(QStringLiteral(VANTA_VERSION)));
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(30000);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] { handleReleaseReply(reply); });
}

void UmuInstaller::handleReleaseReply(QNetworkReply *reply)
{
    if (m_operation != Operation::FetchingRelease || m_reply != reply) {
        reply->deleteLater();
        return;
    }
    m_reply.clear();
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        failOperation(Vanta::tr("Could not reach GitHub: %1").arg(reply->errorString()));
        return;
    }
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (status.isValid() && status.toInt() != 200) {
        failOperation(Vanta::tr("GitHub returned HTTP %1 while looking up the latest release.")
                          .arg(status.toInt()));
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        failOperation(Vanta::tr("GitHub returned an unreadable release description: %1")
                          .arg(parseError.errorString()));
        return;
    }

    const QJsonObject release = document.object();
    const QJsonArray assets = release.value(QStringLiteral("assets")).toArray();
    const QString name = zipappAssetName(assets);
    const QString url = zipappAssetUrl(assets, name);
    if (name.isEmpty() || url.isEmpty()) {
        failOperation(Vanta::tr("The latest umu-launcher release does not publish a zipapp archive."));
        return;
    }

    m_temporaryDir = std::make_unique<QTemporaryDir>();
    if (!m_temporaryDir->isValid()) {
        failOperation(Vanta::tr("Could not create a temporary folder for the download."));
        return;
    }
    m_archivePath = m_temporaryDir->filePath(QFileInfo(name).fileName());

    beginOperation(Operation::Downloading, Vanta::tr("Downloading umu-launcher…"));
    QNetworkRequest download{QUrl(url)};
    download.setHeader(QNetworkRequest::UserAgentHeader,
                       QStringLiteral("Vanta/%1").arg(QStringLiteral(VANTA_VERSION)));
    download.setTransferTimeout(120000);
    QNetworkReply *assetReply = m_network->get(download);
    m_reply = assetReply;

    auto *file = new QFile(m_archivePath, this);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        assetReply->abort();
        const QString error = file->errorString();
        file->deleteLater();
        failOperation(Vanta::tr("Could not write the download to %1: %2").arg(m_archivePath, error));
        return;
    }
    m_writeFailed = false;
    m_writeError.clear();
    m_downloadedBytes = 0;
    connect(assetReply, &QNetworkReply::readyRead, this, [this, assetReply, file] {
        if (m_operation != Operation::Downloading || m_reply != assetReply || m_writeFailed)
            return;
        const QByteArray data = assetReply->readAll();
        if (data.isEmpty())
            return;
        m_downloadedBytes += data.size();
        if (m_downloadedBytes > kMaxArchiveBytes) {
            m_writeFailed = true;
            m_writeError = Vanta::tr("The download is larger than expected.");
            assetReply->abort();
            return;
        }
        if (file->write(data) != data.size()) {
            // A full disk still lets the transfer finish, so the failure has
            // to stop it here instead of reaching tar with a partial archive.
            m_writeFailed = true;
            m_writeError = file->errorString();
            assetReply->abort();
        }
    });
    connect(assetReply, &QNetworkReply::finished, this, [this, assetReply, file] {
        if (file->isOpen()) {
            const QByteArray rest = assetReply->readAll();
            if (!rest.isEmpty()) {
                m_downloadedBytes += rest.size();
                if (m_downloadedBytes > kMaxArchiveBytes) {
                    m_writeFailed = true;
                    m_writeError = Vanta::tr("The download is larger than expected.");
                } else if (file->write(rest) != rest.size()) {
                    m_writeFailed = true;
                    m_writeError = file->errorString();
                }
            }
            if (!file->flush() && !m_writeFailed) {
                m_writeFailed = true;
                m_writeError = file->errorString();
            }
            file->close();
        }
        file->deleteLater();
        handleDownloadFinished(assetReply);
    });
}

void UmuInstaller::handleDownloadFinished(QNetworkReply *reply)
{
    if (m_operation != Operation::Downloading || m_reply != reply) {
        reply->deleteLater();
        return;
    }
    m_reply.clear();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorText = reply->errorString();
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    reply->deleteLater();

    if (m_writeFailed) {
        const QString error = m_writeError;
        failOperation(Vanta::tr("Could not write the download to %1: %2").arg(m_archivePath, error));
        return;
    }
    if (error != QNetworkReply::NoError) {
        failOperation(Vanta::tr("The download failed: %1").arg(errorText));
        return;
    }
    if (status.isValid() && status.toInt() != 200) {
        failOperation(Vanta::tr("The download server returned HTTP %1.").arg(status.toInt()));
        return;
    }
    const QFileInfo info(m_archivePath);
    if (!info.isFile() || info.size() <= 0) {
        failOperation(Vanta::tr("The downloaded archive is empty."));
        return;
    }
    beginExtraction();
}

void UmuInstaller::beginExtraction()
{
    const QString tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
    if (tar.isEmpty()) {
        failOperation(Vanta::tr("The tar command was not found; the downloaded archive cannot be extracted."));
        return;
    }

    beginOperation(Operation::Extracting, Vanta::tr("Extracting umu-launcher…"));

    // Listing runs as its own process so the dialog keeps repainting and
    // Cancel can stop it while a slow archive is read.
    auto *listing = new QProcess(this);
    m_process = listing;
    connect(listing, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, listing, tar](int exitCode, QProcess::ExitStatus status) {
                listing->deleteLater();
                m_process.clear();
                if (m_operation != Operation::Extracting)
                    return;
                if (status != QProcess::NormalExit || exitCode != 0) {
                    failOperation(Vanta::tr("The downloaded archive could not be read."));
                    return;
                }
                const QStringList members = QString::fromLocal8Bit(listing->readAllStandardOutput())
                                                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                QString error;
                if (!validateArchive(members, &error)) {
                    failOperation(error);
                    return;
                }
                beginExtractionStage(tar);
            });
    connect(listing, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_operation == Operation::Extracting)
            failOperation(Vanta::tr("The tar command could not be started."));
    });
    // -tv lists the type as well as the name, so a symlink entry is visible
    // before anything is written.
    listing->start(tar, {QStringLiteral("-tvf"), m_archivePath});
    QTimer::singleShot(60000, listing, [this, listing] {
        if (m_process == listing && m_operation == Operation::Extracting)
            failOperation(Vanta::tr("Reading the downloaded archive timed out."));
    });
}

bool UmuInstaller::validateArchive(const QStringList &listing, QString *error)
{
    bool found = false;
    bool regular = false;
    for (const QString &rawLine : listing) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.isEmpty())
            continue;
        // umu's own archive has no member names with spaces, so the last field
        // is the path and the first character is the member type. A symlink
        // line ends with " -> target", so the member is before the arrow.
        QString member = fields.constLast();
        const int arrow = line.indexOf(QStringLiteral(" -> "));
        if (arrow >= 0) {
            const QStringList linkFields = line.left(arrow).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (!linkFields.isEmpty())
                member = linkFields.constLast();
        }
        const QStringList parts = member.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (member.startsWith(QLatin1Char('/')) || member.startsWith(QLatin1Char('\\'))
            || parts.contains(QStringLiteral(".."))) {
            if (error) {
                *error = Vanta::tr("The downloaded archive contains a path outside its own folder: %1")
                             .arg(member);
            }
            return false;
        }
        if (member == QStringLiteral("umu/umu-run")) {
            found = true;
            regular = line.startsWith(QLatin1Char('-'));
        }
    }
    if (!found) {
        if (error)
            *error = Vanta::tr("The downloaded archive does not contain the umu-run entry point.");
        return false;
    }
    if (!regular) {
        if (error)
            *error = Vanta::tr("The umu-run entry point in the downloaded archive is not a regular file.");
        return false;
    }
    return true;
}

void UmuInstaller::beginExtractionStage(const QString &tar)
{
    auto *process = new QProcess(this);
    m_process = process;
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process](int exitCode, QProcess::ExitStatus status) {
                process->deleteLater();
                m_process.clear();
                if (m_operation != Operation::Extracting)
                    return;
                if (status != QProcess::NormalExit || exitCode != 0) {
                    failOperation(Vanta::tr("The archive could not be extracted: %1")
                                      .arg(QString::fromLocal8Bit(process->readAllStandardError()).trimmed()));
                    return;
                }
                beginVerification();
            });
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_operation == Operation::Extracting)
            failOperation(Vanta::tr("The tar command could not be started."));
    });
    process->start(tar, {QStringLiteral("-xf"), m_archivePath, QStringLiteral("-C"),
                         m_temporaryDir->path(), QStringLiteral("umu/umu-run")});
    QTimer::singleShot(60000, process, [this, process] {
        if (m_process == process && m_operation == Operation::Extracting)
            failOperation(Vanta::tr("Extracting the downloaded archive timed out."));
    });
}

void UmuInstaller::beginVerification()
{
    const QString staged = QDir(m_temporaryDir->path()).filePath(QStringLiteral("umu/umu-run"));
    const QFileInfo info(staged);
    // tar would happily extract a symlink member, and following one would make
    // Vanta copy whatever it points at into its own folder.
    if (!info.isFile() || info.isSymLink()) {
        failOperation(Vanta::tr("The extracted umu-run entry point is missing or is not a regular file."));
        return;
    }
    QFile::setPermissions(staged, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                      | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                      | QFileDevice::ReadOther | QFileDevice::ExeOther);

    beginOperation(Operation::Verifying, Vanta::tr("Checking that umu-launcher starts…"));

    auto *process = new QProcess(this);
    m_process = process;
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process, staged](int exitCode, QProcess::ExitStatus status) {
                process->deleteLater();
                m_process.clear();
                if (m_operation != Operation::Verifying)
                    return;
                const QString output = QString::fromLocal8Bit(process->readAllStandardOutput()
                                                              + process->readAllStandardError())
                                           .trimmed();
                // A zipapp that cannot run with this system's python3 is a
                // failed install, not a launcher that fails later at launch.
                if (status != QProcess::NormalExit || exitCode != 0
                    || !output.startsWith(QStringLiteral("umu-launcher version"))) {
                    failOperation(Vanta::tr("The downloaded umu-launcher did not start: %1")
                                      .arg(output.isEmpty() ? Vanta::tr("no output") : output));
                    return;
                }
                m_version = output.section(QLatin1Char('\n'), 0, 0).trimmed();

                QString error;
                if (!commit(staged, &error)) {
                    failOperation(error);
                    return;
                }
                completeOperation(Vanta::tr("Installed %1.").arg(m_version));
            });
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        // A staged copy on a noexec mount never starts, and Qt reports that
        // through errorOccurred instead of finished.
        if (error == QProcess::FailedToStart && m_operation == Operation::Verifying) {
            failOperation(Vanta::tr("The downloaded umu-launcher could not be started. It needs python3 "
                                    "and a temporary folder that allows running programs."));
        }
    });
    process->start(staged, {QStringLiteral("--version")});
    QTimer::singleShot(60000, process, [this, process] {
        if (m_process == process && m_operation == Operation::Verifying)
            failOperation(Vanta::tr("Checking the downloaded umu-launcher timed out."));
    });
}

bool UmuInstaller::commit(const QString &stagedExecutable, QString *error)
{
    const QString root = UmuLauncher::managedRoot();
    if (!QDir().mkpath(root)) {
        if (error)
            *error = Vanta::tr("Could not create the umu-launcher folder: %1").arg(QDir::toNativeSeparators(root));
        return false;
    }

    // Two Vanta windows share this folder. The lock makes staging and the
    // replace one step, so one window cannot publish a file the other is
    // still writing.
    QLockFile lock(QDir(root).filePath(QStringLiteral("install.lock")));
    lock.setStaleLockTime(30000);
    if (!lock.tryLock(1000)) {
        if (error)
            *error = Vanta::tr("Another Vanta window is installing umu-launcher. Try again when it finishes.");
        return false;
    }

    QFile source(stagedExecutable);
    if (!source.open(QIODevice::ReadOnly)) {
        if (error)
            *error = Vanta::tr("Could not read the downloaded umu-run: %1").arg(source.errorString());
        return false;
    }

    // QSaveFile writes beside the target and renames over it, so an existing
    // umu-run stays usable until the replacement is complete.
    const QString targetPath = UmuLauncher::managedExecutable();
    QSaveFile target(targetPath);
    if (!target.open(QIODevice::WriteOnly)) {
        if (error)
            *error = Vanta::tr("Could not write umu-run into %1: %2")
                         .arg(QDir::toNativeSeparators(root), target.errorString());
        return false;
    }
    char buffer[64 * 1024];
    while (true) {
        const qint64 read = source.read(buffer, sizeof(buffer));
        if (read < 0) {
            if (error)
                *error = Vanta::tr("Could not read the downloaded umu-run: %1").arg(source.errorString());
            target.cancelWriting();
            return false;
        }
        if (read == 0)
            break;
        if (target.write(buffer, read) != read) {
            if (error)
                *error = Vanta::tr("Could not write umu-run into %1: %2")
                             .arg(QDir::toNativeSeparators(root), target.errorString());
            target.cancelWriting();
            return false;
        }
    }
    source.close();
    if (!target.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                               | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                               | QFileDevice::ReadOther | QFileDevice::ExeOther)) {
        if (error)
            *error = Vanta::tr("Could not make umu-run executable in %1: %2")
                         .arg(QDir::toNativeSeparators(root), target.errorString());
        target.cancelWriting();
        return false;
    }
    if (!target.commit()) {
        if (error)
            *error = Vanta::tr("Could not move umu-run into place at %1: %2")
                         .arg(QDir::toNativeSeparators(targetPath), target.errorString());
        return false;
    }
    return true;
}

void UmuInstaller::remove()
{
    if (busy())
        return;
    const QString root = UmuLauncher::managedRoot();
    const QString target = UmuLauncher::managedExecutable();
    beginOperation(Operation::Removing, Vanta::tr("Removing umu-launcher..."));
    if (!QDir(root).exists()) {
        completeOperation(Vanta::tr("umu-launcher was removed."));
        return;
    }
    {
        // The lock lives in the folder being removed, so it has to be released
        // before the folder can go.
        QLockFile lock(QDir(root).filePath(QStringLiteral("install.lock")));
        lock.setStaleLockTime(30000);
        if (!lock.tryLock(1000)) {
            failOperation(Vanta::tr("Another Vanta window is using umu-launcher. Try again in a moment."));
            return;
        }
        if (QFileInfo::exists(target) && !QFile::remove(target)) {
            failOperation(Vanta::tr("Could not remove %1.").arg(QDir::toNativeSeparators(target)));
            return;
        }
    }
    if (!QDir().rmdir(root) && QDir(root).exists()) {
        failOperation(Vanta::tr("umu-run was removed, but the folder %1 could not be deleted.")
                          .arg(QDir::toNativeSeparators(root)));
        return;
    }
    completeOperation(Vanta::tr("umu-launcher was removed."));
}

void UmuInstaller::cancel()
{
    if (!busy())
        return;
    resetOperation();
}

void UmuInstaller::beginOperation(Operation operation, const QString &message)
{
    m_operation = operation;
    emit busyChanged(true);
    emit progress(message);
}

void UmuInstaller::failOperation(const QString &message)
{
    resetOperation();
    emit failed(message);
}

void UmuInstaller::completeOperation(const QString &message)
{
    resetOperation();
    emit finished(message);
}

void UmuInstaller::resetOperation()
{
    m_operation = Operation::None;
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->deleteLater();
        m_process.clear();
    }
    if (m_reply) {
        m_reply->abort();
        m_reply->deleteLater();
        m_reply.clear();
    }
    m_temporaryDir.reset();
    m_archivePath.clear();
    m_writeFailed = false;
    m_writeError.clear();
    m_downloadedBytes = 0;
    emit busyChanged(false);
}