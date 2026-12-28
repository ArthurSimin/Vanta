#include "LibraryBackup.h"

#include "CoverFetcher.h"
#include "I18n.h"
#include "Storage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>

namespace {

constexpr int kFormatVersion = 1;
constexpr qint64 kMaxCoverBytes = 32 * 1024 * 1024;
constexpr qint64 kMaxBackupBytes = qint64(1024) * 1024 * 1024;

QString formatName()
{
    return QStringLiteral("vanta-library-backup");
}

bool isCoverExtension(const QString &extension)
{
    static const QStringList known = {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                      QStringLiteral("webp"), QStringLiteral("svg"), QStringLiteral("ico")};
    return known.contains(extension);
}

} // namespace

QString LibraryBackup::suggestedFileName()
{
    return QStringLiteral("vanta-library-%1.vantabackup")
        .arg(QDate::currentDate().toString(Qt::ISODate));
}

QString LibraryBackup::fileFilter()
{
    return Vanta::tr("Vanta backups (*.vantabackup);;All files (*)");
}

QString LibraryBackup::safetyCopyPath(const QString &configDirectory)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    return QDir(configDirectory).filePath(QStringLiteral("backups/before-restore-%1.vantabackup").arg(stamp));
}

bool LibraryBackup::write(const QString &path, const QList<Game> &games, const AppSettings &settings,
                          QString *error)
{
    QJsonArray gameArray;
    QJsonObject covers;
    for (const Game &game : games) {
        gameArray.append(game.toJson());
        const QString extension = QFileInfo(game.coverPath).suffix().toLower();
        QFile cover(game.coverPath);
        if (game.coverPath.isEmpty() || !isCoverExtension(extension) || cover.size() > kMaxCoverBytes
            || !cover.open(QIODevice::ReadOnly)) {
            continue;
        }
        QJsonObject entry;
        entry.insert(QStringLiteral("extension"), extension);
        entry.insert(QStringLiteral("data"), QString::fromLatin1(cover.readAll().toBase64()));
        covers.insert(game.id, entry);
    }

    QJsonObject settingsObject = settings.toJson();
    settingsObject.remove(QStringLiteral("steamGridDbApiKey"));

    QJsonObject root;
    root.insert(QStringLiteral("format"), formatName());
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("createdAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    root.insert(QStringLiteral("games"), gameArray);
    root.insert(QStringLiteral("settings"), settingsObject);
    root.insert(QStringLiteral("covers"), covers);
    return Storage::writeJsonAtomically(path, root, error);
}

bool LibraryBackup::read(const QString &path, LibraryBackupContents *contents, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };

    // Not Storage::readJsonObject(): it renames a file it cannot parse, and
    // this one belongs to the user.
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(Vanta::tr("Could not read %1: %2").arg(path, file.errorString()));
    if (file.size() > kMaxBackupBytes)
        return fail(Vanta::tr("%1 is too large to be a Vanta backup.").arg(path));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(QStringLiteral("format")).toString() != formatName()
        || !root.value(QStringLiteral("games")).isArray()
        || !root.value(QStringLiteral("settings")).isObject()) {
        return fail(Vanta::tr("%1 is not a Vanta backup, or it is damaged.").arg(path));
    }
    if (root.value(QStringLiteral("version")).toInt() > kFormatVersion)
        return fail(Vanta::tr("This backup was made by a newer version of Vanta. Update Vanta to restore it."));

    LibraryBackupContents result;
    QSet<QString> ids;
    const QJsonArray gameArray = root.value(QStringLiteral("games")).toArray();
    for (const QJsonValue &value : gameArray) {
        const Game game = Game::fromJson(value.toObject());
        if (game.id.isEmpty() || ids.contains(game.id))
            continue;
        ids.insert(game.id);
        result.games.append(game);
    }
    const QJsonObject covers = root.value(QStringLiteral("covers")).toObject();
    for (auto it = covers.constBegin(); it != covers.constEnd(); ++it) {
        const QJsonObject entry = it.value().toObject();
        LibraryBackupContents::Cover cover;
        cover.extension = entry.value(QStringLiteral("extension")).toString();
        cover.data = QByteArray::fromBase64(entry.value(QStringLiteral("data")).toString().toLatin1());
        if (ids.contains(it.key()) && isCoverExtension(cover.extension) && !cover.data.isEmpty())
            result.covers.insert(it.key(), cover);
    }
    result.settings = AppSettings::fromJson(root.value(QStringLiteral("settings")).toObject());
    result.createdAt = QDateTime::fromString(root.value(QStringLiteral("createdAt")).toString(), Qt::ISODate);
    *contents = result;
    return true;
}

void LibraryBackup::restoreCovers(LibraryBackupContents &contents)
{
    for (Game &game : contents.games) {
        const auto cover = contents.covers.constFind(game.id);
        if (cover == contents.covers.constEnd() || QFileInfo(game.coverPath).isFile())
            continue;
        const QString target = CoverFetcher::suggestedCoverPath(game.id, cover->extension);
        QSaveFile file(target);
        if (file.open(QIODevice::WriteOnly) && file.write(cover->data) == cover->data.size() && file.commit())
            game.coverPath = target;
    }
}
