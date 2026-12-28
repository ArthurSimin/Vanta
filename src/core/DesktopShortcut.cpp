#include "DesktopShortcut.h"

#include "I18n.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

constexpr int kIconSize = 256;
const char kIdKey[] = "X-Vanta-GameId=";

QString dataDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

// Library ids are UUIDs, but library.json can be edited by hand and the id ends
// up in file names here.
QString safeId(const QString &id)
{
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9_-]"));
    QString result = id;
    return result.replace(unsafe, QStringLiteral("_"));
}

// String values in a desktop entry know \n, \t, \r and \\ only.
QString escapedValue(QString value)
{
    value.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    value.replace(QLatin1Char('\n'), QLatin1Char(' '));
    value.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return value.simplified();
}

// Exec has its own quoting underneath the string escaping above, and a percent
// sign would otherwise start a field code.
QString quotedArgument(const QString &argument)
{
    QString quoted;
    for (const QChar character : argument) {
        if (character == QLatin1Char('"') || character == QLatin1Char('`')
            || character == QLatin1Char('$') || character == QLatin1Char('\\')) {
            quoted.append(QLatin1Char('\\'));
        } else if (character == QLatin1Char('%')) {
            quoted.append(QLatin1Char('%'));
        }
        quoted.append(character);
    }
    quoted.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    return QLatin1Char('"') + quoted + QLatin1Char('"');
}

QString idLine(const QString &gameId)
{
    return QLatin1String(kIdKey) + escapedValue(gameId);
}

bool belongsTo(const QString &path, const QString &gameId)
{
    QFile file(path);
    // Desktop entries are small; anything larger is not one Vanta wrote.
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024)
        return false;
    return QString::fromUtf8(file.readAll()).split(QLatin1Char('\n')).contains(idLine(gameId));
}

QString vantaProgram()
{
    const QString own = QCoreApplication::applicationFilePath();
    const QString installed = QStandardPaths::findExecutable(QStringLiteral("vanta"));
    // The plain name survives a package that moves the binary.
    if (!installed.isEmpty()
        && QFileInfo(installed).canonicalFilePath() == QFileInfo(own).canonicalFilePath()) {
        return QStringLiteral("vanta");
    }
    return own;
}

} // namespace

QString DesktopShortcut::directory(Location location)
{
    if (location == Location::Desktop)
        return QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    return QDir(dataDirectory()).filePath(QStringLiteral("applications"));
}

QString DesktopShortcut::iconPath(const QString &gameId)
{
    return QDir(dataDirectory()).filePath(QStringLiteral("vanta/icons/%1.png").arg(safeId(gameId)));
}

QString DesktopShortcut::existingEntry(Location location, const QString &gameId)
{
    const QDir folder(directory(location));
    const QStringList entries = folder.entryList({QStringLiteral("*.desktop")}, QDir::Files);
    for (const QString &entry : entries) {
        const QString path = folder.filePath(entry);
        if (belongsTo(path, gameId))
            return path;
    }
    return {};
}

// Covers are portrait and may be WebP, which menus do not reliably show, so the
// shortcut gets a square PNG cut from the middle.
QString DesktopShortcut::writeIcon(const Game &game)
{
    const QString fallback = QStringLiteral("vanta");
    if (game.coverPath.isEmpty())
        return fallback;
    const QImage cover = QImageReader(game.coverPath).read();
    if (cover.isNull())
        return fallback;
    const int side = qMin(cover.width(), cover.height());
    const QImage icon = cover.copy((cover.width() - side) / 2, (cover.height() - side) / 2, side, side)
                            .scaled(kIconSize, kIconSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QString path = iconPath(game.id);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !icon.save(&file, "PNG") || !file.commit())
        return fallback;
    return path;
}

QString DesktopShortcut::contents(const Game &game, const QString &program, const QString &icon)
{
    const QStringList lines = {
        QStringLiteral("[Desktop Entry]"),
        QStringLiteral("Type=Application"),
        QStringLiteral("Version=1.0"),
        QStringLiteral("Name=") + escapedValue(game.name),
        QStringLiteral("Comment=") + escapedValue(Vanta::tr("Launch %1 with Vanta").arg(game.name)),
        QStringLiteral("Exec=") + quotedArgument(program) + QStringLiteral(" --launch ")
            + quotedArgument(game.id),
        QStringLiteral("Icon=") + escapedValue(icon),
        QStringLiteral("Terminal=false"),
        QStringLiteral("Categories=Game;"),
        idLine(game.id),
        QString()};
    return lines.join(QLatin1Char('\n'));
}

QString DesktopShortcut::create(const Game &game, Location location, QString *error)
{
    const QString folder = directory(location);
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        if (error)
            *error = Vanta::tr("The folder for the shortcut could not be created: %1").arg(folder);
        return {};
    }

    QString path = existingEntry(location, game.id);
    if (path.isEmpty()) {
        QString base = QStringLiteral("vanta-game-") + safeId(game.id);
        if (location == Location::Desktop) {
            // Desktops show the file name in some setups, so it is the title.
            QString title = game.name.simplified();
            title.replace(QLatin1Char('/'), QLatin1Char('-'));
            while (title.startsWith(QLatin1Char('.')))
                title.remove(0, 1);
            title = title.left(80).trimmed();
            if (!title.isEmpty())
                base = title;
        }
        path = QDir(folder).filePath(base + QStringLiteral(".desktop"));
        for (int number = 2; QFileInfo::exists(path) || QFileInfo(path).isSymLink(); ++number)
            path = QDir(folder).filePath(QStringLiteral("%1 (%2).desktop").arg(base).arg(number));
    }

    QSaveFile file(path);
    const QByteArray data = contents(game, vantaProgram(), writeIcon(game)).toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
        if (error)
            *error = Vanta::tr("Could not write %1: %2").arg(path, file.errorString());
        return {};
    }
    // Plasma and GNOME refuse to start a desktop file that is not executable.
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                        | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    if (!file.commit()) {
        if (error)
            *error = Vanta::tr("Could not write %1: %2").arg(path, file.errorString());
        return {};
    }
    return path;
}

int DesktopShortcut::removeAll(const QString &gameId)
{
    int removed = 0;
    for (const Location location : {Location::ApplicationMenu, Location::Desktop}) {
        const QString path = existingEntry(location, gameId);
        if (!path.isEmpty() && QFile::remove(path))
            ++removed;
    }
    QFile::remove(iconPath(gameId));
    return removed;
}
