#include "QuickAdd.h"

#include "I18n.h"
#include "RunnerDetector.h"
#include "Scanner.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <utility>

namespace {

// Letters and digits only, so "Hollow Knight" and "hollow_knight" compare equal.
QString squashed(const QString &text)
{
    QString result;
    for (const QChar character : text) {
        if (character.isLetterOrNumber())
            result.append(character.toLower());
    }
    return result;
}

bool isGenericExecutableName(const QString &name)
{
    static const QStringList generic = {
        QStringLiteral("game"), QStringLiteral("launcher"), QStringLiteral("launch"),
        QStringLiteral("gamelauncher"), QStringLiteral("launchgame"), QStringLiteral("start"),
        QStringLiteral("startgame"), QStringLiteral("play"), QStringLiteral("run"),
        QStringLiteral("rungame"), QStringLiteral("main"), QStringLiteral("app"),
        QStringLiteral("client"), QStringLiteral("bootstrapper"), QStringLiteral("eosauthlauncher"),
        QStringLiteral("startprotectedgame"), QStringLiteral("nw"), QStringLiteral("shipping")};
    return generic.contains(squashed(name));
}

// Folders that belong to an engine's layout rather than to a title.
bool isLayoutFolder(const QString &name)
{
    static const QStringList layout = {
        QStringLiteral("bin"), QStringLiteral("binaries"), QStringLiteral("win64"),
        QStringLiteral("win32"), QStringLiteral("wingdk"), QStringLiteral("x64"),
        QStringLiteral("x86"), QStringLiteral("x8664"), QStringLiteral("linux"),
        QStringLiteral("linux64"), QStringLiteral("windows"), QStringLiteral("retail"),
        QStringLiteral("release"), QStringLiteral("build"), QStringLiteral("dist"),
        QStringLiteral("game"), QStringLiteral("system"), QStringLiteral("windowsnoeditor")};
    return layout.contains(squashed(name));
}

// Folders that hold many games. Their name is never the title of one of them.
bool isCollectionFolder(const QFileInfo &folder)
{
    static const QStringList collections = {
        QStringLiteral("games"), QStringLiteral("downloads"), QStringLiteral("desktop"),
        QStringLiteral("documents"), QStringLiteral("common"), QStringLiteral("steamapps"),
        QStringLiteral("drivec"), QStringLiteral("programfiles"), QStringLiteral("programfilesx86"),
        QStringLiteral("home"), QStringLiteral("mnt"), QStringLiteral("media"), QStringLiteral("tmp"),
        QStringLiteral("opt")};
    return folder.isRoot() || folder.absoluteFilePath() == QDir::homePath()
        || folder.absolutePath() == QStringLiteral("/home")
        || collections.contains(squashed(folder.fileName()));
}

QString tidied(QString name)
{
    // "Foo-Win64-Shipping" and "Foo_x64" name a build of Foo, not a title.
    static const QRegularExpression buildSuffix(
        QStringLiteral("[-_. ]+(win(32|64)|wingdk|linux|x86[-_]64|amd64|x64|x86)([-_ ]+(shipping|test|development))?$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression versionSuffix(
        QStringLiteral("[-_ ]+(v\\d+(\\.\\d+)*|\\d+(\\.\\d+){2,})$"),
        QRegularExpression::CaseInsensitiveOption);
    name.remove(buildSuffix);
    name.remove(versionSuffix);
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    return name.simplified();
}

QString titleFolder(const QString &executable)
{
    QFileInfo folder(QFileInfo(executable).absolutePath());
    // An Unreal layout is Title/Project/Binaries/Win64, so a few levels are
    // enough; walking further would only reach the user's own folders.
    for (int level = 0; level < 4; ++level) {
        if (isCollectionFolder(folder))
            return {};
        if (!isLayoutFolder(folder.fileName()))
            return tidied(folder.fileName());
        folder = QFileInfo(folder.absolutePath());
    }
    return {};
}

std::pair<int, int> buildVersion(const QString &buildName)
{
    static const QRegularExpression numbers(QStringLiteral("(\\d+)(?:[.-](\\d+))?"));
    const QRegularExpressionMatch match = numbers.match(buildName);
    if (!match.hasMatch())
        return {0, 0};
    return {match.captured(1).toInt(), match.captured(2).toInt()};
}

QString comparablePath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
}

// Turns the runner path a default or profile asks for into one that exists.
bool resolveBuild(Game &game, const AppSettings &settings, QString *error, QStringList *notes)
{
    const QString wanted = game.runnerPath;
    if (game.runner == RunnerType::Wine) {
        if (!wanted.isEmpty() && RunnerDetector::validateWine(wanted))
            return true;
        // An empty path is resolved to the custom or system Wine at launch.
        game.runnerPath.clear();
        if (RunnerDetector::wineExecutable(settings).isEmpty()) {
            if (error)
                *error = Vanta::tr("Wine was not found. Install it with Download runners in the main menu, or "
                                   "choose Proton in Settings → Adding games.");
            return false;
        }
        if (!wanted.isEmpty() && notes) {
            notes->append(Vanta::tr("The chosen Wine build is missing (%1), so the custom or system Wine is used.")
                              .arg(wanted));
        }
        return true;
    }

    if (!wanted.isEmpty() && RunnerDetector::validateProton(wanted))
        return true;
    game.runnerPath = QuickAdd::automaticProtonPath(settings);
    if (game.runnerPath.isEmpty()) {
        if (error)
            *error = Vanta::tr("No Proton build was found. Install one with Download runners in the main menu, "
                               "or choose Wine in Settings → Adding games.");
        return false;
    }
    if (!wanted.isEmpty() && notes) {
        notes->append(Vanta::tr("The chosen Proton build is missing (%1), so %2 is used.")
                          .arg(wanted,
                               QFileInfo(RunnerDetector::protonBaseDirectory(game.runnerPath)).fileName()));
    }
    return true;
}

} // namespace

bool QuickAdd::needsWindowsRunner(const QString &path)
{
    return path.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)
        || GameScanner::isWindowsExecutable(path);
}

QString QuickAdd::automaticProtonPath(const AppSettings &settings)
{
    QString best;
    bool bestIsGe = false;
    std::pair<int, int> bestVersion{-1, -1};
    for (const RunnerEntry &entry : RunnerDetector::protonEntries(settings)) {
        if (!RunnerDetector::validateProton(entry.path))
            continue;
        const bool ge = entry.buildName.startsWith(QStringLiteral("GE-Proton"), Qt::CaseInsensitive);
        // Compared as numbers: as text, GE-Proton9-27 would outrank GE-Proton10-1.
        const std::pair<int, int> version = buildVersion(entry.buildName);
        if (best.isEmpty() || (ge && !bestIsGe) || (ge == bestIsGe && version > bestVersion)) {
            best = entry.path;
            bestIsGe = ge;
            bestVersion = version;
        }
    }
    return best;
}

bool QuickAdd::applyWindowsDefaults(Game &game, const AppSettings &settings,
                                    QString *error, QStringList *notes)
{
    if (const ConfigProfile *profile = settings.profile(settings.defaultProfile))
        return applyProfile(game, *profile, settings, error, notes);

    const bool wine = settings.defaultWindowsRunner == RunnerType::Wine;
    game.platform = Platform::Windows;
    game.wineD3D = settings.defaultWineD3D;
    game.nativeWayland = settings.defaultNativeWayland;
    game.steamOverlay = settings.defaultSteamOverlay;
    game.useSteamRuntime = settings.defaultSteamRuntime;
    game.runner = wine ? RunnerType::Wine : RunnerType::Proton;
    game.runnerPath = wine ? settings.defaultWinePath : settings.defaultProtonPath;
    return resolveBuild(game, settings, error, notes);
}

bool QuickAdd::applyProfile(Game &game, const ConfigProfile &profile, const AppSettings &settings,
                            QString *error, QStringList *notes)
{
    profile.applyTo(game);
    return resolveBuild(game, settings, error, notes);
}

QString QuickAdd::suggestedName(const QString &executable)
{
    const QFileInfo info(executable);
    const QString own = tidied(info.completeBaseName());
    const QString folder = titleFolder(executable);
    if (folder.isEmpty())
        return own.isEmpty() ? info.fileName() : own;
    if (own.isEmpty() || isGenericExecutableName(own))
        return folder;
    // "witcher3.exe" inside "The Witcher 3 Wild Hunt": the folder is the same
    // title written out in full, which is also what a cover lookup needs. Very
    // short names are left alone because they match by accident.
    const QString ownKey = squashed(own);
    const QString folderKey = squashed(folder);
    if (ownKey == folderKey || (ownKey.size() >= 4 && folderKey.contains(ownKey)))
        return folder;
    return own;
}

QString QuickAdd::existingGameId(const QList<Game> &games, const QString &executable)
{
    const QString wanted = comparablePath(executable);
    for (const Game &game : games) {
        if (!game.executable.isEmpty() && comparablePath(game.executable) == wanted)
            return game.id;
    }
    return {};
}

QuickAddResult QuickAdd::build(const QString &path, const AppSettings &settings)
{
    QuickAddResult result;
    const QFileInfo info(path);
    if (info.isDir()) {
        result.error = Vanta::tr("%1 is a folder. Choose the game's executable inside it.").arg(info.fileName());
        return result;
    }
    if (path.trimmed().isEmpty() || !info.isFile()) {
        result.error = Vanta::tr("The executable does not exist: %1").arg(path);
        return result;
    }

    Game game = Game::create();
    game.executable = info.absoluteFilePath();
    game.gameDirectory = info.absolutePath();
    game.name = suggestedName(game.executable);
    game.modifiedAt = QDateTime::currentDateTime();

    if (needsWindowsRunner(game.executable)) {
        if (!applyWindowsDefaults(game, settings, &result.error, &result.notes))
            return result;
    } else {
        if (!info.isExecutable()) {
            result.error = Vanta::tr("%1 is neither a Windows .exe nor marked as executable.")
                               .arg(info.fileName());
            return result;
        }
        game.runner = RunnerType::Native;
        game.platform = Platform::Linux;
    }
    result.game = game;
    return result;
}
