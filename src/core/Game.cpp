#include "Game.h"

#include "I18n.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>

namespace {

constexpr int kFallbackColorCount = 12;

// Append-only: a stored slot is an index into this table, so changing a value
// or reordering entries would recolour existing libraries. Every entry keeps at
// least 4.5:1 contrast against the white initials.
const QColor kFallbackPalette[kFallbackColorCount] = {
    QColor(QStringLiteral("#b91c1c")), QColor(QStringLiteral("#be185d")),
    QColor(QStringLiteral("#6d28d9")), QColor(QStringLiteral("#4338ca")),
    QColor(QStringLiteral("#1d4ed8")), QColor(QStringLiteral("#0e7490")),
    QColor(QStringLiteral("#0f766e")), QColor(QStringLiteral("#047857")),
    QColor(QStringLiteral("#4d7c0f")), QColor(QStringLiteral("#a16207")),
    QColor(QStringLiteral("#c2410c")), QColor(QStringLiteral("#78350f")),
};

} // namespace

int gameFallbackColorCount()
{
    return kFallbackColorCount;
}

int gameFallbackColorIndexForName(const QString &name)
{
    // FNV-1a over the folded UTF-8 bytes: stable across platforms and runs, and
    // insensitive to the case and surrounding whitespace a user might retype.
    const QByteArray bytes = name.trimmed().toCaseFolded().toUtf8();
    quint32 hash = 2166136261u;
    for (char byte : bytes) {
        hash ^= static_cast<quint8>(byte);
        hash *= 16777619u;
    }
    return static_cast<int>(hash % static_cast<quint32>(kFallbackColorCount));
}

QColor gameFallbackColor(int index)
{
    if (index < 0 || index >= kFallbackColorCount)
        index = 0;
    return kFallbackPalette[index];
}

int Game::fallbackColorIndex() const
{
    if (fallbackColor >= 0 && fallbackColor < gameFallbackColorCount())
        return fallbackColor;
    return gameFallbackColorIndexForName(name);
}

static QString dateToString(const QDateTime &dateTime)
{
    return dateTime.isValid() ? dateTime.toUTC().toString(Qt::ISODateWithMs) : QString();
}

static QDateTime dateFromString(const QString &value)
{
    if (value.isEmpty())
        return {};
    QDateTime result = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!result.isValid())
        result = QDateTime::fromString(value, Qt::ISODate);
    return result;
}

Game Game::create()
{
    Game game;
    game.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    game.addedAt = QDateTime::currentDateTime();
    game.modifiedAt = game.addedAt;
    return game;
}

bool Game::executableExists() const
{
    return !executable.isEmpty() && QFileInfo::exists(executable) && QFileInfo(executable).isFile();
}

bool Game::umuEnabled(const AppSettings &settings) const
{
    return resolveToolToggle(umuToggle, settings.defaultUmu);
}

bool Game::gameModeEnabled(const AppSettings &settings) const
{
    return resolveToolToggle(gameModeToggle, settings.defaultGameMode);
}

bool Game::mangoHudEnabled(const AppSettings &settings) const
{
    return resolveToolToggle(mangoHudToggle, settings.defaultMangoHud);
}

bool Game::gamescopeEnabled(const AppSettings &settings) const
{
    return resolveToolToggle(gamescopeToggle, settings.defaultGamescope);
}

QString Game::effectiveDirectory() const
{
    if (!gameDirectory.isEmpty())
        return QDir::cleanPath(gameDirectory);
    if (!executable.isEmpty())
        return QFileInfo(executable).absolutePath();
    return QString();
}

QString Game::effectiveWorkingDirectory() const
{
    if (!workingDirectory.isEmpty())
        return workingDirectory;
    if (!executable.isEmpty())
        return QFileInfo(executable).absolutePath();
    return effectiveDirectory();
}

QJsonObject Game::toJson() const
{
    QJsonObject environmentObject;
    for (auto it = environment.cbegin(); it != environment.cend(); ++it)
        environmentObject.insert(it.key(), it.value());

    QJsonObject object;
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("source"), source);
    object.insert(QStringLiteral("gameDirectory"), gameDirectory);
    object.insert(QStringLiteral("executable"), executable);
    object.insert(QStringLiteral("launchArguments"), launchArguments);
    object.insert(QStringLiteral("preArguments"), preArguments);
    object.insert(QStringLiteral("workingDirectory"), workingDirectory);
    object.insert(QStringLiteral("environment"), environmentObject);
    object.insert(QStringLiteral("runner"), runnerName(runner));
    object.insert(QStringLiteral("platform"), platformName(platform));
    object.insert(QStringLiteral("runnerPath"), runnerPath);
    object.insert(QStringLiteral("winePrefix"), winePrefix);
    object.insert(QStringLiteral("wineD3D"), wineD3D);
    object.insert(QStringLiteral("nativeWayland"), nativeWayland);
    object.insert(QStringLiteral("steamOverlay"), steamOverlay);
    object.insert(QStringLiteral("useSteamRuntime"), useSteamRuntime);
    object.insert(QStringLiteral("umuToggle"), toolToggleName(umuToggle));
    object.insert(QStringLiteral("gameModeToggle"), toolToggleName(gameModeToggle));
    object.insert(QStringLiteral("mangoHudToggle"), toolToggleName(mangoHudToggle));
    object.insert(QStringLiteral("gamescopeToggle"), toolToggleName(gamescopeToggle));
    object.insert(QStringLiteral("gamescopeArguments"), gamescopeArguments);
    object.insert(QStringLiteral("bepinexCompatibility"), bepinexCompatibility);
    object.insert(QStringLiteral("thunderstoreCommunity"), thunderstoreCommunity);
    object.insert(QStringLiteral("wineDllOverrides"), wineDllOverrides);
    object.insert(QStringLiteral("coverPath"), coverPath);
    object.insert(QStringLiteral("fallbackColor"), fallbackColorIndex());
    object.insert(QStringLiteral("onlineFixMode"), onlineFixModeName(onlineFixMode));
    object.insert(QStringLiteral("fixKind"), fixKindName(fixKind));
    object.insert(QStringLiteral("realAppId"), realAppId);
    object.insert(QStringLiteral("fakeAppId"), fakeAppId);
    object.insert(QStringLiteral("fixPath"), fixPath);
    object.insert(QStringLiteral("photonLauncherDir"), photonLauncherDir);
    object.insert(QStringLiteral("compatibility"), static_cast<int>(compatibility));
    object.insert(QStringLiteral("lastScanned"), dateToString(lastScanned));
    object.insert(QStringLiteral("playtimeSeconds"), playtimeSeconds);
    object.insert(QStringLiteral("lastPlayed"), dateToString(lastPlayed));
    object.insert(QStringLiteral("favorite"), favorite);
    object.insert(QStringLiteral("categories"), QJsonArray::fromStringList(categories));
    object.insert(QStringLiteral("addedAt"), dateToString(addedAt));
    object.insert(QStringLiteral("modifiedAt"), dateToString(modifiedAt));
    return object;
}

Game Game::fromJson(const QJsonObject &object)
{
    Game game;
    // Keep a missing id empty: loadLibrary assigns one and saves it back, so
    // the id that keys logs and the scan cache stays stable across restarts.
    game.id = object.value(QStringLiteral("id")).toString();
    game.name = object.value(QStringLiteral("name")).toString();
    game.source = object.value(QStringLiteral("source")).toString(QStringLiteral("Manual"));
    game.gameDirectory = object.value(QStringLiteral("gameDirectory")).toString();
    game.executable = object.value(QStringLiteral("executable")).toString();
    game.launchArguments = object.value(QStringLiteral("launchArguments")).toString();
    game.preArguments = object.value(QStringLiteral("preArguments")).toString();
    game.workingDirectory = object.value(QStringLiteral("workingDirectory")).toString();
    const QJsonObject environmentObject = object.value(QStringLiteral("environment")).toObject();
    for (auto it = environmentObject.constBegin(); it != environmentObject.constEnd(); ++it)
        game.environment.insert(it.key(), it.value().toString());
    game.runner = runnerFromName(object.value(QStringLiteral("runner")).toString());
    game.platform = platformFromName(object.value(QStringLiteral("platform")).toString(
        game.runner == RunnerType::Wine || game.runner == RunnerType::Proton ? QStringLiteral("Windows") : QStringLiteral("Linux")));
    game.runnerPath = object.value(QStringLiteral("runnerPath")).toString();
    game.winePrefix = object.value(QStringLiteral("winePrefix")).toString();
    game.wineD3D = object.value(QStringLiteral("wineD3D")).toBool(false);
    game.nativeWayland = object.value(QStringLiteral("nativeWayland")).toBool(false);
    game.steamOverlay = object.value(QStringLiteral("steamOverlay")).toBool(true);
    game.useSteamRuntime = object.value(QStringLiteral("useSteamRuntime")).toBool(false);
    game.umuToggle = toolToggleFromName(object.value(QStringLiteral("umuToggle")).toString());
    game.gameModeToggle = toolToggleFromName(object.value(QStringLiteral("gameModeToggle")).toString());
    game.mangoHudToggle = toolToggleFromName(object.value(QStringLiteral("mangoHudToggle")).toString());
    game.gamescopeToggle = toolToggleFromName(object.value(QStringLiteral("gamescopeToggle")).toString());
    game.gamescopeArguments = object.value(QStringLiteral("gamescopeArguments")).toString();
    game.bepinexCompatibility = object.value(QStringLiteral("bepinexCompatibility")).toBool(false);
    game.thunderstoreCommunity = object.value(QStringLiteral("thunderstoreCommunity")).toString();
    game.wineDllOverrides = object.value(QStringLiteral("wineDllOverrides")).toString();
    game.coverPath = object.value(QStringLiteral("coverPath")).toString();
    const int fallback = object.value(QStringLiteral("fallbackColor")).toInt(-1);
    game.fallbackColor = fallback >= 0 && fallback < gameFallbackColorCount()
        ? fallback : gameFallbackColorIndexForName(game.name);
    game.onlineFixMode = onlineFixModeFromName(object.value(QStringLiteral("onlineFixMode")).toString());
    game.fixKind = fixKindFromName(object.value(QStringLiteral("fixKind")).toString());
    game.realAppId = object.value(QStringLiteral("realAppId")).toString();
    game.fakeAppId = object.value(QStringLiteral("fakeAppId")).toString();
    game.fixPath = object.value(QStringLiteral("fixPath")).toString();
    game.photonLauncherDir = object.value(QStringLiteral("photonLauncherDir")).toString();
    const int state = object.value(QStringLiteral("compatibility")).toInt(static_cast<int>(ScanState::NotScanned));
    game.compatibility = state >= static_cast<int>(ScanState::NotScanned) && state <= static_cast<int>(ScanState::ScanError)
        ? static_cast<ScanState>(state) : ScanState::NotScanned;
    game.lastScanned = dateFromString(object.value(QStringLiteral("lastScanned")).toString());
    game.playtimeSeconds = static_cast<qint64>(object.value(QStringLiteral("playtimeSeconds")).toDouble());
    game.lastPlayed = dateFromString(object.value(QStringLiteral("lastPlayed")).toString());
    game.favorite = object.value(QStringLiteral("favorite")).toBool(false);
    QStringList storedCategories;
    const QJsonArray categoryArray = object.value(QStringLiteral("categories")).toArray();
    for (const QJsonValue &value : categoryArray)
        storedCategories.append(value.toString());
    game.categories = categoriesFromText(storedCategories.join(QLatin1Char(',')));
    game.addedAt = dateFromString(object.value(QStringLiteral("addedAt")).toString());
    game.modifiedAt = dateFromString(object.value(QStringLiteral("modifiedAt")).toString());
    return game;
}

ConfigProfile ConfigProfile::fromGame(const QString &name, const Game &game)
{
    ConfigProfile profile;
    profile.name = name;
    profile.runner = game.runner == RunnerType::Wine ? RunnerType::Wine : RunnerType::Proton;
    profile.runnerPath = game.runnerPath;
    profile.wineD3D = game.wineD3D;
    profile.nativeWayland = game.nativeWayland;
    profile.steamOverlay = game.steamOverlay;
    profile.useSteamRuntime = game.useSteamRuntime;
    profile.umuToggle = game.umuToggle;
    profile.gameModeToggle = game.gameModeToggle;
    profile.mangoHudToggle = game.mangoHudToggle;
    profile.gamescopeToggle = game.gamescopeToggle;
    profile.gamescopeArguments = game.gamescopeArguments;
    profile.environment = game.environment;
    return profile;
}

void ConfigProfile::applyTo(Game &game) const
{
    game.runner = runner;
    game.platform = Platform::Windows;
    game.runnerPath = runnerPath;
    game.wineD3D = wineD3D;
    game.nativeWayland = nativeWayland;
    game.steamOverlay = steamOverlay;
    game.useSteamRuntime = useSteamRuntime;
    game.umuToggle = umuToggle;
    game.gameModeToggle = gameModeToggle;
    game.mangoHudToggle = mangoHudToggle;
    game.gamescopeToggle = gamescopeToggle;
    game.gamescopeArguments = gamescopeArguments;
    for (auto it = environment.cbegin(); it != environment.cend(); ++it)
        game.environment.insert(it.key(), it.value());
}

QJsonObject ConfigProfile::toJson() const
{
    // The same keys and tokens as a game, so both are read by one parser.
    Game game;
    applyTo(game);
    const QJsonObject all = game.toJson();
    QJsonObject object;
    for (const QString &key : {QStringLiteral("runner"), QStringLiteral("runnerPath"),
                               QStringLiteral("wineD3D"), QStringLiteral("nativeWayland"),
                               QStringLiteral("steamOverlay"), QStringLiteral("useSteamRuntime"),
                               QStringLiteral("umuToggle"), QStringLiteral("gameModeToggle"),
                               QStringLiteral("mangoHudToggle"), QStringLiteral("gamescopeToggle"),
                               QStringLiteral("gamescopeArguments"), QStringLiteral("environment")}) {
        object.insert(key, all.value(key));
    }
    object.insert(QStringLiteral("name"), name);
    return object;
}

ConfigProfile ConfigProfile::fromJson(const QJsonObject &object)
{
    return fromGame(object.value(QStringLiteral("name")).toString().simplified(), Game::fromJson(object));
}

const ConfigProfile *AppSettings::profile(const QString &name) const
{
    for (const ConfigProfile &candidate : profiles) {
        if (!name.isEmpty() && candidate.name == name)
            return &candidate;
    }
    return nullptr;
}

QJsonObject AppSettings::toJson() const
{
    QJsonArray protons;
    for (const QString &path : customProtonPaths)
        protons.append(path);

    QJsonObject object;
    object.insert(QStringLiteral("theme"), themeChoiceName(theme));
    object.insert(QStringLiteral("language"), language);
    object.insert(QStringLiteral("animations"), animations);
    object.insert(QStringLiteral("coverSize"), coverSizeName(coverSize));
    object.insert(QStringLiteral("sortMode"), sortModeName(sortMode));
    object.insert(QStringLiteral("ascending"), ascending);
    object.insert(QStringLiteral("viewMode"), viewModeName(viewMode));
    object.insert(QStringLiteral("showBadges"), showBadges);
    object.insert(QStringLiteral("rememberSidebarSelection"), rememberSidebarSelection);
    object.insert(QStringLiteral("lastSidebarItem"), lastSidebarItem);
    object.insert(QStringLiteral("automaticScanning"), automaticScanning);
    object.insert(QStringLiteral("rescanOnDirectoryChange"), rescanOnDirectoryChange);
    object.insert(QStringLiteral("scanDepth"), scanDepth);
    object.insert(QStringLiteral("scanEntryLimit"), scanEntryLimit);
    object.insert(QStringLiteral("rememberCollapsedGroups"), rememberCollapsedGroups);
    object.insert(QStringLiteral("collapsedGroups"), collapsedGroups);
    object.insert(QStringLiteral("tutorialCompleted"), tutorialCompleted);
    object.insert(QStringLiteral("onlineFixPrompt"), onlineFixPromptName(onlineFixPrompt));
    object.insert(QStringLiteral("requireSteamForOnlineFix"), requireSteamForOnlineFix);
    object.insert(QStringLiteral("customWinePath"), customWinePath);
    object.insert(QStringLiteral("customProtonPaths"), protons);
    object.insert(QStringLiteral("lastView"), viewModeName(viewMode));
    object.insert(QStringLiteral("windowGeometry"), QString::fromLatin1(windowGeometry.toBase64()));
    object.insert(QStringLiteral("windowMaximized"), windowMaximized);
    object.insert(QStringLiteral("steamGridDbApiKey"), steamGridDbApiKey);
    object.insert(QStringLiteral("fetchCoversAutomatically"), fetchCoversAutomatically);
    object.insert(QStringLiteral("wineLogLevel"), wineLogLevelName(wineLogLevel));
    object.insert(QStringLiteral("defaultUmu"), defaultUmu);
    object.insert(QStringLiteral("defaultGameMode"), defaultGameMode);
    object.insert(QStringLiteral("defaultMangoHud"), defaultMangoHud);
    object.insert(QStringLiteral("defaultGamescope"), defaultGamescope);
    object.insert(QStringLiteral("defaultGamescopeArguments"), defaultGamescopeArguments);
    object.insert(QStringLiteral("defaultWindowsRunner"), runnerName(defaultWindowsRunner));
    object.insert(QStringLiteral("defaultProtonPath"), defaultProtonPath);
    object.insert(QStringLiteral("defaultWinePath"), defaultWinePath);
    object.insert(QStringLiteral("defaultWineD3D"), defaultWineD3D);
    object.insert(QStringLiteral("defaultNativeWayland"), defaultNativeWayland);
    object.insert(QStringLiteral("defaultSteamOverlay"), defaultSteamOverlay);
    object.insert(QStringLiteral("defaultSteamRuntime"), defaultSteamRuntime);
    QJsonArray profileArray;
    for (const ConfigProfile &entry : profiles)
        profileArray.append(entry.toJson());
    object.insert(QStringLiteral("profiles"), profileArray);
    object.insert(QStringLiteral("defaultProfile"), defaultProfile);
    QJsonArray hiddenRunnersArray;
    for (const QString &runner : hiddenRunners)
        hiddenRunnersArray.append(runner);
    object.insert(QStringLiteral("hideNeedsAttention"), hideNeedsAttention);
    object.insert(QStringLiteral("hiddenRunners"), hiddenRunnersArray);
    return object;
}

AppSettings AppSettings::fromJson(const QJsonObject &object)
{
    AppSettings settings;
    settings.theme = themeChoiceFromName(object.value(QStringLiteral("theme")).toString());
    // Keep only a code Vanta knows, so a hand-edited settings.json cannot leave
    // the picker pointing at a language that has no catalog.
    const QString storedLanguage = object.value(QStringLiteral("language")).toString(QStringLiteral("system"));
    settings.language = QStringLiteral("system");
    if (storedLanguage == QStringLiteral("system") || storedLanguage == QStringLiteral("en")) {
        settings.language = storedLanguage;
    } else {
        for (const I18n::Language &language : I18n::languages()) {
            if (language.code == storedLanguage) {
                settings.language = storedLanguage;
                break;
            }
        }
    }
    settings.animations = object.value(QStringLiteral("animations")).toBool(true);
    settings.coverSize = coverSizeFromName(object.value(QStringLiteral("coverSize")).toString());
    settings.sortMode = sortModeFromName(object.value(QStringLiteral("sortMode")).toString());
    settings.ascending = object.value(QStringLiteral("ascending")).toBool(true);
    settings.viewMode = viewModeFromName(object.value(QStringLiteral("viewMode")).toString());
    settings.showBadges = object.value(QStringLiteral("showBadges")).toBool(true);
    settings.rememberSidebarSelection = object.value(QStringLiteral("rememberSidebarSelection")).toBool(true);
    settings.lastSidebarItem = object.value(QStringLiteral("lastSidebarItem")).toString(QStringLiteral("library.games"));
    settings.automaticScanning = object.value(QStringLiteral("automaticScanning")).toBool(true);
    settings.rescanOnDirectoryChange = object.value(QStringLiteral("rescanOnDirectoryChange")).toBool(true);
    settings.scanDepth = qBound(2, object.value(QStringLiteral("scanDepth")).toInt(8), 24);
    settings.scanEntryLimit = qBound(1000, object.value(QStringLiteral("scanEntryLimit")).toInt(40000), 250000);
    settings.rememberCollapsedGroups = object.value(QStringLiteral("rememberCollapsedGroups")).toBool(true);
    settings.collapsedGroups = object.value(QStringLiteral("collapsedGroups")).toObject();
    settings.tutorialCompleted = object.value(QStringLiteral("tutorialCompleted")).toBool(false);
    settings.onlineFixPrompt = onlineFixPromptFromName(object.value(QStringLiteral("onlineFixPrompt")).toString());
    settings.requireSteamForOnlineFix = object.value(QStringLiteral("requireSteamForOnlineFix")).toBool(true);
    settings.customWinePath = object.value(QStringLiteral("customWinePath")).toString();
    const QJsonArray protons = object.value(QStringLiteral("customProtonPaths")).toArray();
    for (const QJsonValue &value : protons)
        settings.customProtonPaths.append(value.toString());
    settings.lastView = viewModeName(settings.viewMode);
    settings.windowGeometry = QByteArray::fromBase64(
        object.value(QStringLiteral("windowGeometry")).toString().toLatin1());
    settings.windowMaximized = object.value(QStringLiteral("windowMaximized")).toBool(false);
    settings.steamGridDbApiKey = object.value(QStringLiteral("steamGridDbApiKey")).toString();
    settings.fetchCoversAutomatically = object.value(QStringLiteral("fetchCoversAutomatically")).toBool(true);
    settings.wineLogLevel = wineLogLevelFromName(object.value(QStringLiteral("wineLogLevel")).toString());
    settings.defaultUmu = object.value(QStringLiteral("defaultUmu")).toBool(false);
    settings.defaultGameMode = object.value(QStringLiteral("defaultGameMode")).toBool(false);
    settings.defaultMangoHud = object.value(QStringLiteral("defaultMangoHud")).toBool(false);
    settings.defaultGamescope = object.value(QStringLiteral("defaultGamescope")).toBool(false);
    settings.defaultGamescopeArguments = object.value(QStringLiteral("defaultGamescopeArguments")).toString();
    // Only Wine and Proton can start a Windows game, so anything else in the
    // file falls back to Proton.
    settings.defaultWindowsRunner =
        runnerFromName(object.value(QStringLiteral("defaultWindowsRunner")).toString()) == RunnerType::Wine
        ? RunnerType::Wine : RunnerType::Proton;
    settings.defaultProtonPath = object.value(QStringLiteral("defaultProtonPath")).toString();
    settings.defaultWinePath = object.value(QStringLiteral("defaultWinePath")).toString();
    settings.defaultWineD3D = object.value(QStringLiteral("defaultWineD3D")).toBool(false);
    settings.defaultNativeWayland = object.value(QStringLiteral("defaultNativeWayland")).toBool(false);
    settings.defaultSteamOverlay = object.value(QStringLiteral("defaultSteamOverlay")).toBool(true);
    settings.defaultSteamRuntime = object.value(QStringLiteral("defaultSteamRuntime")).toBool(false);
    const QJsonArray profileArray = object.value(QStringLiteral("profiles")).toArray();
    for (const QJsonValue &value : profileArray) {
        const ConfigProfile entry = ConfigProfile::fromJson(value.toObject());
        if (!entry.name.isEmpty() && !settings.profile(entry.name))
            settings.profiles.append(entry);
    }
    const QString defaultProfile = object.value(QStringLiteral("defaultProfile")).toString();
    if (settings.profile(defaultProfile))
        settings.defaultProfile = defaultProfile;
    settings.hideNeedsAttention = object.value(QStringLiteral("hideNeedsAttention")).toBool(false);
    const QJsonArray hiddenRunnersArray = object.value(QStringLiteral("hiddenRunners")).toArray();
    for (const QJsonValue &value : hiddenRunnersArray) {
        const QString runner = value.toString();
        if (!runner.isEmpty() && !settings.hiddenRunners.contains(runner))
            settings.hiddenRunners.append(runner);
    }
    return settings;
}

QStringList categoriesFromText(const QString &text, const QStringList &known)
{
    QStringList result;
    const QStringList parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        QString name = part.simplified();
        for (const QString &existing : known) {
            if (existing.compare(name, Qt::CaseInsensitive) == 0)
                name = existing;
        }
        if (!name.isEmpty() && !result.contains(name, Qt::CaseInsensitive))
            result.append(name);
    }
    return result;
}

QStringList categoriesInUse(const QList<Game> &games)
{
    QStringList result;
    for (const Game &game : games) {
        for (const QString &category : game.categories) {
            if (!result.contains(category, Qt::CaseInsensitive))
                result.append(category);
        }
    }
    std::sort(result.begin(), result.end(), [](const QString &left, const QString &right) {
        return QString::localeAwareCompare(left, right) < 0;
    });
    return result;
}

QString formatPlaytime(qint64 seconds)
{
    if (seconds <= 0)
        return Vanta::tr("Never played");
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;
    if (hours > 0)
        return Vanta::tr("%1h %2m").arg(hours).arg(minutes);
    if (minutes > 0)
        return Vanta::tr("%1m").arg(minutes);
    return Vanta::tr("<1m");
}

QString formatLastPlayed(const QDateTime &dateTime)
{
    if (!dateTime.isValid())
        return Vanta::tr("Never");
    return dateTime.toLocalTime().toString(QStringLiteral("d MMM yyyy, HH:mm"));
}

QString initialsForGame(const QString &name)
{
    const QStringList words = name.split(QRegularExpression(QStringLiteral("[\\s_-]+")), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return QStringLiteral("?");
    if (words.size() == 1)
        return words.first().left(2).toUpper();
    return (words.first().left(1) + words.at(1).left(1)).toUpper();
}
