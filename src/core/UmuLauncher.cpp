#include "UmuLauncher.h"

#include "Game.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QStandardPaths>

namespace {

bool hasToolManifest(const QString &directory)
{
    if (directory.isEmpty())
        return false;
    return QFileInfo(QDir(directory).filePath(QStringLiteral("toolmanifest.vdf"))).isFile();
}

// umu treats an id that is not a Steam app id as a non-Steam entry, so the
// slug is only a fallback for games whose app id Vanta does not know.
QString slugFor(const QString &name)
{
    QString slug;
    bool pendingDash = false;
    for (const QChar character : name) {
        if (character.isLetterOrNumber() && character.unicode() < 128) {
            if (pendingDash && !slug.isEmpty())
                slug.append(QLatin1Char('-'));
            pendingDash = false;
            slug.append(character.toLower());
        } else {
            pendingDash = true;
        }
    }
    return slug;
}

} // namespace

QString UmuLauncher::managedRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/vanta/tools/umu");
}

QString UmuLauncher::managedExecutable()
{
    return QDir(managedRoot()).filePath(QStringLiteral("umu-run"));
}

QString UmuLauncher::systemExecutable()
{
    return QStandardPaths::findExecutable(QStringLiteral("umu-run"));
}

QString UmuLauncher::executable()
{
    const QString system = systemExecutable();
    if (!system.isEmpty())
        return system;
    const QString managed = managedExecutable();
    const QFileInfo info(managed);
    if (info.isFile() && info.isExecutable())
        return managed;
    return {};
}

bool UmuLauncher::isManaged()
{
    const QString resolved = executable();
    return !resolved.isEmpty() && resolved == managedExecutable();
}

bool UmuLauncher::hasManagedCopy()
{
    return QFileInfo::exists(managedExecutable());
}

QString UmuLauncher::gameIdFor(const Game &game)
{
    return gameIdFor(game.realAppId, game.name, game.id);
}

QString UmuLauncher::gameIdFor(const QString &realAppId, const QString &name, const QString &fallbackId)
{
    const QString real = normalizeAppId(realAppId);
    if (!real.isEmpty())
        return real;
    const QString slug = slugFor(name);
    if (!slug.isEmpty())
        return QStringLiteral("umu-") + slug;
    return QStringLiteral("umu-") + fallbackId;
}

QString UmuLauncher::lookupAppIdFor(const Game &game)
{
    return normalizeAppId(game.realAppId);
}

QString UmuLauncher::normalizeAppId(const QString &appId)
{
    QString id = appId.trimmed();
    if (id.isEmpty())
        return {};
    int first = 0;
    while (first + 1 < id.size() && id.at(first) == QLatin1Char('0'))
        ++first;
    if (first > 0)
        id.remove(0, first);
    return id;
}

QString UmuLauncher::protonDirectoryFor(const QString &protonCommand)
{
    if (protonCommand.trimmed().isEmpty())
        return {};
    const QFileInfo info(protonCommand);
    if (info.isDir())
        return hasToolManifest(info.absoluteFilePath()) ? info.absoluteFilePath() : QString();

    // A launcher on PATH or a path the user picked can be a symlink into the
    // build. The manifest lives next to the target, not next to the link.
    const QString canonical = info.canonicalFilePath();
    const QString script = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
    const QString directory = QFileInfo(script).absolutePath();
    if (hasToolManifest(directory))
        return directory;
    // A build keeps its proton script at the top level, but a few layouts put
    // it one directory down.
    const QString parent = QFileInfo(directory).absolutePath();
    if (hasToolManifest(parent))
        return parent;
    return {};
}

QString UmuLauncher::versionString(const QString &executablePath)
{
    if (executablePath.isEmpty())
        return {};
    // The key includes size and mtime so reinstalling or upgrading the copy
    // does not keep reporting the version that was there when the app opened.
    const QFileInfo info(executablePath);
    const QString key = QStringLiteral("%1|%2|%3")
                            .arg(executablePath)
                            .arg(info.size())
                            .arg(info.lastModified().toMSecsSinceEpoch());
    static QHash<QString, QString> cache;
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd())
        return cached.value();

    QProcess process;
    process.start(executablePath, {QStringLiteral("--version")});
    QString version;
    if (process.waitForStarted(1000) && process.waitForFinished(1000)) {
        const QString output = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        version = output.section(QLatin1Char('\n'), 0, 0).trimmed();
    }
    if (version.isEmpty())
        return {};
    cache.insert(key, version);
    return version;
}