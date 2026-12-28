#include "LaunchPlan.h"
#include "I18n.h"
#include "OnlineFix.h"
#include "RunnerDetector.h"
#include "SteamPrecondition.h"
#include "UmuLauncher.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>

namespace {
QString quoted(const QString &value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    if (escaped.contains(QLatin1Char(' ')) || escaped.contains(QLatin1Char('\t')))
        return QStringLiteral("\"%1\"").arg(escaped);
    return escaped;
}


QString resolveCommand(const QString &configured, const QString &fallbackName, bool directoryStyle, QString *error)
{
    if (configured.trimmed().isEmpty()) {
        const QString found = QStandardPaths::findExecutable(fallbackName);
        if (found.isEmpty() && error)
            *error = Vanta::tr("%1 was not found. Set a runner path in the game's settings.").arg(fallbackName);
        return found;
    }
    const QFileInfo info(configured);
    if (directoryStyle) {
        const QString resolved = RunnerDetector::protonExecutable(configured);
        if (!resolved.isEmpty())
            return resolved;
    }
    if (!info.exists()) {
        const QString found = QStandardPaths::findExecutable(configured);
        if (!found.isEmpty())
            return found;
        if (error)
            *error = Vanta::tr("Runner path does not exist: %1").arg(configured);
        return {};
    }
    if (info.isDir()) {
        if (error) {
            *error = directoryStyle
                ? Vanta::tr("No Proton launcher was found in %1").arg(configured)
                : Vanta::tr("The runner path points to a directory, not an executable: %1").arg(configured);
        }
        return {};
    }
    if (!info.isExecutable()) {
        if (error)
            *error = Vanta::tr("The runner is not executable: %1").arg(configured);
        return {};
    }
    return info.absoluteFilePath();
}

// A Wine build folder is accepted in the editor and in Settings, so a path that
// points at the unpacked build has to resolve to its wine binary instead of
// being rejected as "a directory, not an executable".
QString wineExecutableInBuildFolder(const QString &path)
{
    const QFileInfo info(path);
    if (info.isFile())
        return info.fileName() == QStringLiteral("wine") || info.fileName() == QStringLiteral("wine64")
            ? info.absoluteFilePath() : QString();
    if (!info.isDir())
        return QString();
    for (const QString &relative : {QStringLiteral("bin/wine"), QStringLiteral("bin/wine64"),
                                    QStringLiteral("wine"), QStringLiteral("wine64")}) {
        const QString candidate = QDir(path).filePath(relative);
        if (QFileInfo(candidate).isFile())
            return QFileInfo(candidate).absoluteFilePath();
    }
    return {};
}

QString resolveWineCommand(const QString &configured, QString *error)
{
    if (configured.trimmed().isEmpty())
        return resolveCommand(configured, QStringLiteral("wine"), false, error);

    const QFileInfo info(configured);
    if (info.isDir()) {
        const QString wine = wineExecutableInBuildFolder(configured);
        if (wine.isEmpty()) {
            if (error)
                *error = Vanta::tr("No wine binary was found in the Wine build folder: %1").arg(configured);
            return {};
        }
        if (!QFileInfo(wine).isExecutable()) {
            if (error)
                *error = Vanta::tr("The Wine binary is not executable: %1").arg(wine);
            return {};
        }
        return wine;
    }
    return resolveCommand(configured, QStringLiteral("wine"), false, error);
}
}

bool LaunchPlanBuilder::isControlledEnvironmentKey(const QString &key)
{
    static const QSet<QString> controlled = {
        QStringLiteral("WINEPREFIX"),
        QStringLiteral("WINEDLLOVERRIDES"),
        QStringLiteral("WINEDEBUG"),
        QStringLiteral("STEAM_COMPAT_DATA_PATH"),
        QStringLiteral("STEAM_COMPAT_CLIENT_INSTALL_PATH"),
        QStringLiteral("PROTON_USE_WINED3D"),
        QStringLiteral("PROTON_ENABLE_WAYLAND"),
        QStringLiteral("STEAMAPPID"),
        QStringLiteral("STEAMGAMEID"),
        QStringLiteral("STEAMOVERLAYGAMEID"),
        QStringLiteral("ENABLE_VK_LAYER_VALVE_STEAM_OVERLAY_1"),
        QStringLiteral("LD_PRELOAD"),
        // umu-launcher reads these, so a stored value would be overwritten at
        // launch and silently ignored otherwise.
        QStringLiteral("GAMEID"),
        QStringLiteral("PROTONPATH")
    };
    return controlled.contains(key.trimmed().toUpper());
}

QString LaunchPlanBuilder::effectivePrefix(const Game &game)
{
    if (!game.winePrefix.trimmed().isEmpty())
        return QDir::cleanPath(game.winePrefix);
    QString base = game.executable.trimmed().isEmpty()
        ? QString() : QFileInfo(game.executable).absolutePath();
    if (base.isEmpty())
        base = game.effectiveDirectory();
    if (base.isEmpty())
        return {};
    return QDir(base).filePath(QStringLiteral("Vanta Prefix"));
}

QString LaunchPlanBuilder::effectiveWinePrefix(const Game &game)
{
    return QDir(effectivePrefix(game)).filePath(QStringLiteral("pfx"));
}

QString LaunchPlanBuilder::wineServerFor(const Game &game, const AppSettings &settings,
                                         const QString &protonProgram)
{
    if (game.runner == RunnerType::Proton) {
        QString base;
        if (!protonProgram.isEmpty()) {
            QFileInfo protonInfo(protonProgram);
            base = protonInfo.absolutePath();
            if (QFileInfo(base).fileName() == QStringLiteral("bin"))
                base = QFileInfo(base).absolutePath();
            if (QFileInfo(base).fileName() == QStringLiteral("files"))
                base = QFileInfo(base).absolutePath();
        }
        if (!base.isEmpty()) {
            const QFileInfo candidate(QDir(base).filePath(QStringLiteral("files/bin/wineserver")));
            if (candidate.exists())
                return candidate.absoluteFilePath();
        }
        const QString fallback = QStandardPaths::findExecutable(QStringLiteral("wineserver"));
        if (!fallback.isEmpty())
            return fallback;
        return {};
    }
    QString wine;
    // The same fallback the launch command uses: stopping a game through another
    // build's wineserver fails when the two versions differ.
    const QString configuredWine = game.runnerPath.trimmed().isEmpty()
        ? settings.customWinePath : game.runnerPath;
    if (!configuredWine.trimmed().isEmpty()) {
        // A build folder is valid input, and its wineserver lives next to the
        // wine binary, not at the folder root.
        const QString resolvedWine = wineExecutableInBuildFolder(configuredWine);
        if (!resolvedWine.isEmpty())
            wine = QFileInfo(resolvedWine).absolutePath();
        else if (QFileInfo(configuredWine).isFile())
            wine = QFileInfo(configuredWine).absolutePath();
    }
    if (wine.isEmpty()) {
        const QString found = QStandardPaths::findExecutable(QStringLiteral("wine"));
        if (!found.isEmpty())
            wine = QFileInfo(found).absolutePath();
    }
    if (!wine.isEmpty()) {
        const QFileInfo sibling(QDir(wine).filePath(QStringLiteral("wineserver")));
        if (sibling.exists())
            return sibling.absoluteFilePath();
        // A distro layout keeps wineserver a level above bin/.
        const QFileInfo upper(QDir(wine).filePath(QStringLiteral("../wineserver")));
        if (upper.exists())
            return upper.absoluteFilePath();
    }
    return QStandardPaths::findExecutable(QStringLiteral("wineserver"));
}

QStringList LaunchPlanBuilder::splitArguments(const QString &arguments)
{
    if (arguments.trimmed().isEmpty())
        return {};
    return QProcess::splitCommand(arguments);
}

QString LaunchPlanBuilder::overridePreview(const Game &game, const OnlineFixInfo &onlineFixInfo,
                                           bool includeOnlineFix, bool includeBepInEx)
{
    return OnlineFixOverrides::compose(game, onlineFixInfo, includeOnlineFix, includeBepInEx);
}

LaunchPlan LaunchPlanBuilder::build(const Game &game, const AppSettings &settings,
                                    const OnlineFixInfo &onlineFixInfo, bool onlineFixActive,
                                    bool bepinexDetected, QString *error)
{
    LaunchPlan plan;
    plan.runner = game.runner;
    plan.environment = QProcessEnvironment::systemEnvironment();
    auto setEnvironment = [&plan](const QString &key, const QString &value) {
        plan.environment.insert(key, value);
        plan.environmentOverrides.insert(key, value);
    };

    QStringList rejectedEnvironment;
    for (auto it = game.environment.constBegin(); it != game.environment.constEnd(); ++it) {
        if (isControlledEnvironmentKey(it.key())) {
            rejectedEnvironment.append(it.key());
            continue;
        }
        setEnvironment(it.key(), it.value());
    }
    if (!rejectedEnvironment.isEmpty()) {
        rejectedEnvironment.removeDuplicates();
        rejectedEnvironment.sort(Qt::CaseInsensitive);
        plan.diagnostics.append(QStringLiteral("Ignored protected environment variable(s) stored with this game: %1")
                                    .arg(rejectedEnvironment.join(QStringLiteral(", "))));
    }

    plan.onlineFixApplied = onlineFixActive;
    plan.bepinexApplied = game.bepinexCompatibility && bepinexDetected;
    plan.prefixBase = effectivePrefix(game);
    plan.winePrefix = QDir(plan.prefixBase).filePath(QStringLiteral("pfx"));
    plan.realAppId = onlineFixActive ? onlineFixInfo.realAppId : game.realAppId;
    plan.fakeAppId = onlineFixActive ? onlineFixInfo.fakeAppId : game.fakeAppId;
    if (plan.realAppId.isEmpty())
        plan.realAppId = game.realAppId;
    if (plan.fakeAppId.isEmpty())
        plan.fakeAppId = game.fakeAppId;

    // A runner change can leave umu switched on for a game that no longer runs
    // Proton. It cannot do anything there, and a stale toggle must not fail a
    // launch the user did not touch.
    if (game.runner != RunnerType::Proton && game.umuEnabled(settings)) {
        plan.diagnostics.append(QStringLiteral(
            "umu-launcher is enabled for this game, but it only runs Proton builds. "
            "The game starts with the configured runner."));
    }

    const QString executable = QFileInfo(game.executable).absoluteFilePath();
    QStringList command;
    QStringList postArgs = splitArguments(game.launchArguments);
    const QFileInfo executableInfo(executable);

    if (game.runner == RunnerType::Native) {
        if (executable.isEmpty() || !executableInfo.exists() || !executableInfo.isFile()) {
            if (error)
                *error = Vanta::tr("The game executable is missing: %1").arg(game.executable);
            return {};
        }
        if (!executableInfo.isExecutable()) {
            if (error)
                *error = Vanta::tr("The game executable is not executable: %1").arg(executable);
            return {};
        }
        // A Windows preloader never loads into a Linux process, so native
        // BepInEx is injected through the doorstop launcher script the pack
        // ships. Without it the game still starts, but the preloader does not.
        QString nativeLauncher;
        if (plan.bepinexApplied) {
            for (const QString &base : {game.effectiveDirectory(), executableInfo.absolutePath()}) {
                if (base.isEmpty())
                    continue;
                const QString script = QDir(base).filePath(QStringLiteral("run_bepinex.sh"));
                if (QFileInfo(script).isFile()) {
                    nativeLauncher = QFileInfo(script).absoluteFilePath();
                    break;
                }
            }
            if (nativeLauncher.isEmpty()) {
                plan.diagnostics.append(QStringLiteral(
                    "BepInEx compatibility is enabled and BepInEx was detected, but no run_bepinex.sh "
                    "launcher was found, so the native game starts without the doorstop preloader."));
            } else if (!QFileInfo(nativeLauncher).isExecutable()) {
                if (error)
                    *error = Vanta::tr("The BepInEx launcher script is not executable: %1")
                                 .arg(nativeLauncher);
                return {};
            }
        }
        if (!nativeLauncher.isEmpty()) {
            command << nativeLauncher << executable;
            command << postArgs;
            setEnvironment(QStringLiteral("DOORSTOP_ENABLE"), QStringLiteral("TRUE"));
            plan.diagnostics.append(QStringLiteral(
                "Native BepInEx: launching through run_bepinex.sh so the doorstop preloader loads."));
        } else {
            command << executable;
            command << postArgs;
        }
    } else if (game.runner == RunnerType::Wine) {
        if (!executableInfo.exists() || !executableInfo.isFile()) {
            if (error)
                *error = Vanta::tr("The game executable is missing: %1").arg(game.executable);
            return {};
        }
        QString runnerError;
        const QString configuredWine = game.runnerPath.trimmed().isEmpty()
            ? settings.customWinePath : game.runnerPath;
        const QString wine = resolveWineCommand(configuredWine, &runnerError);
        if (wine.isEmpty()) {
            if (error)
                *error = runnerError.isEmpty() ? Vanta::tr("Wine was not found.") : runnerError;
            return {};
        }
        command << wine << executable;
        command << postArgs;

        const QString overrides = OnlineFixOverrides::compose(game, onlineFixInfo, onlineFixActive, plan.bepinexApplied);
        plan.composedOverrides = overrides;
        setEnvironment(QStringLiteral("WINEPREFIX"), plan.winePrefix);
        setEnvironment(QStringLiteral("WINEDLLOVERRIDES"), overrides);
        setEnvironment(QStringLiteral("WINEDEBUG"), wineDebugValue(settings.wineLogLevel));
        plan.wineServer = wineServerFor(game, settings, QString());
    } else if (game.runner == RunnerType::Proton) {
        if (!executableInfo.exists() || !executableInfo.isFile()) {
            if (error)
                *error = Vanta::tr("The game executable is missing: %1").arg(game.executable);
            return {};
        }
        QString runnerError;
        const QString proton = resolveCommand(game.runnerPath, QStringLiteral("proton"), true, &runnerError);
        if (proton.isEmpty()) {
            if (error)
                *error = runnerError.isEmpty() ? Vanta::tr("Proton was not found.") : runnerError;
            return {};
        }
        const QString overrides = OnlineFixOverrides::compose(game, onlineFixInfo, onlineFixActive, plan.bepinexApplied);
        plan.composedOverrides = overrides;

        // umu replaces the plain `proton run` command. It needs a build with a
        // toolmanifest.vdf, because that is how it asks Proton which runtime
        // container to use; a build without one is a wrong setting, not a
        // missing optional tool, so it fails instead of running plain Proton
        // while the toggle still says umu.
        plan.umuRequested = game.umuEnabled(settings);
        QString umuProtonDirectory;
        if (plan.umuRequested) {
            const QString umu = UmuLauncher::executable();
            if (umu.isEmpty()) {
                plan.umuMissing = true;
                plan.diagnostics.append(QStringLiteral(
                    "umu-launcher was requested for this launch but is not installed. Launching with plain Proton."));
            } else {
                umuProtonDirectory = UmuLauncher::protonDirectoryFor(proton);
                if (umuProtonDirectory.isEmpty()) {
                    if (error) {
                        *error = Vanta::tr("umu-launcher needs a Proton build with a toolmanifest.vdf file. "
                                           "%1 has none. Choose another build in the Runner tab.")
                                     .arg(proton);
                    }
                    return {};
                }
                plan.umuApplied = true;
                plan.umuExecutable = umu;
                plan.umuGameId = UmuLauncher::gameIdFor(plan.realAppId, game.name, game.id);
                plan.diagnostics.append(QStringLiteral("umu-launcher: %1").arg(umu));
                plan.diagnostics.append(QStringLiteral("umu game id: %1").arg(plan.umuGameId));
            }
        }

        if (plan.umuApplied) {
            command << plan.umuExecutable << executable;
            command << postArgs;
        } else {
            command << proton << QStringLiteral("run") << executable;
            command << postArgs;
        }
        setEnvironment(QStringLiteral("WINEDLLOVERRIDES"), overrides);
        setEnvironment(QStringLiteral("WINEDEBUG"), wineDebugValue(settings.wineLogLevel));
        if (plan.umuApplied) {
            // umu passes WINEPREFIX to Proton as STEAM_COMPAT_DATA_PATH, and
            // Proton puts its prefix in <compat data>/pfx. Pointing umu at
            // plan.winePrefix (the pfx itself) would create <pfx>/pfx and
            // strand every prerequisite the plain Proton launch installed.
            setEnvironment(QStringLiteral("GAMEID"), plan.umuGameId);
            setEnvironment(QStringLiteral("PROTONPATH"), umuProtonDirectory);
            setEnvironment(QStringLiteral("WINEPREFIX"), plan.prefixBase);
        } else {
            setEnvironment(QStringLiteral("STEAM_COMPAT_DATA_PATH"), plan.prefixBase);
            setEnvironment(QStringLiteral("STEAM_COMPAT_CLIENT_INSTALL_PATH"), SteamIntegration::steamInstallRoot());
        }
        if (game.wineD3D)
            setEnvironment(QStringLiteral("PROTON_USE_WINED3D"), QStringLiteral("1"));
        if (game.nativeWayland)
            setEnvironment(QStringLiteral("PROTON_ENABLE_WAYLAND"), QStringLiteral("1"));
        if (!plan.realAppId.isEmpty()) {
            setEnvironment(QStringLiteral("SteamAppId"), plan.realAppId);
            setEnvironment(QStringLiteral("SteamGameId"), plan.realAppId);
        }

        if (game.steamOverlay) {
            if (plan.umuApplied) {
                plan.diagnostics.append(QStringLiteral(
                    "The Steam overlay was skipped: umu-launcher clears LD_PRELOAD before starting the game."));
            } else {
                const QString steam = SteamIntegration::steamInstallRoot();
                QStringList overlayPaths;
                for (const QString &relative : {QStringLiteral("ubuntu12_32/gameoverlayrenderer.so"),
                                                QStringLiteral("ubuntu12_64/gameoverlayrenderer.so")}) {
                    const QString candidate = QDir(steam).filePath(relative);
                    if (QFileInfo(candidate).isFile())
                        overlayPaths.append(candidate);
                }
                if (!overlayPaths.isEmpty()) {
                    const QString existing = plan.environment.value(QStringLiteral("LD_PRELOAD"));
                    QString preload = QStringLiteral(":") + overlayPaths.join(QLatin1Char(':'));
                    if (!existing.isEmpty())
                        preload += QLatin1Char(':') + existing;
                    setEnvironment(QStringLiteral("LD_PRELOAD"), preload);
                    setEnvironment(QStringLiteral("ENABLE_VK_LAYER_VALVE_steam_overlay_1"), QStringLiteral("1"));
                    const QString overlayId = plan.fakeAppId.isEmpty() ? QStringLiteral("480") : plan.fakeAppId;
                    setEnvironment(QStringLiteral("SteamOverlayGameId"), overlayId);
                } else {
                    plan.diagnostics.append(QStringLiteral("The Steam overlay was requested, but its renderer libraries were not found under %1.").arg(steam));
                }
            }
        }

        plan.steamRuntimeRequested = game.useSteamRuntime;
        if (game.useSteamRuntime) {
            if (plan.umuApplied) {
                plan.diagnostics.append(QStringLiteral(
                    "The SteamLinuxRuntime wrapper was skipped: umu-launcher runs the game in its own runtime container."));
            } else {
                const QString runtime = SteamIntegration::findSteamRuntime(proton);
                if (runtime.isEmpty()) {
                    plan.steamRuntimeUnavailable = true;
                    plan.diagnostics.append(QStringLiteral("SteamLinuxRuntime was requested but could not be resolved. Launching without the runtime wrapper."));
                } else {
                    plan.usedSteamRuntime = true;
                    plan.diagnostics.append(QStringLiteral("SteamLinuxRuntime wrapper: %1").arg(runtime));
                    QStringList wrapped;
                    wrapped << runtime << QStringLiteral("--") << command;
                    command = wrapped;
                }
            }
        }
        plan.wineServer = wineServerFor(game, settings, proton);
    } else if (game.runner == RunnerType::Flatpak) {
        const QString flatpak = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
        if (flatpak.isEmpty()) {
            if (error)
                *error = Vanta::tr("The flatpak command was not found.");
            return {};
        }
        if (game.runnerPath.trimmed().isEmpty()) {
            if (error)
                *error = Vanta::tr("Set the Flatpak application ID in the runner path field.");
            return {};
        }
        command << flatpak << QStringLiteral("run") << game.runnerPath;
        command << postArgs;
    } else {
        if (game.runnerPath.trimmed().isEmpty()) {
            if (error)
                *error = Vanta::tr("Set the custom runner command.");
            return {};
        }
        const QStringList custom = splitArguments(game.runnerPath);
        if (custom.isEmpty()) {
            if (error)
                *error = Vanta::tr("The custom runner command is empty.");
            return {};
        }
        const QString executablePath = custom.first();
        const QString resolved = QFileInfo(executablePath).isAbsolute()
            ? executablePath : QStandardPaths::findExecutable(executablePath);
        if (resolved.isEmpty() || !QFileInfo::exists(resolved)) {
            if (error)
                *error = Vanta::tr("Custom runner command was not found: %1").arg(executablePath);
            return {};
        }
        command << resolved;
        command << custom.mid(1);
        if (!game.executable.trimmed().isEmpty()) {
            // Dropping a configured-but-missing exe used to launch the runner
            // with no game argument, which looks like a successful launch of
            // nothing. A custom runner may omit the game only when no game
            // executable is configured at all.
            if (!executableInfo.exists() || !executableInfo.isFile()) {
                if (error)
                    *error = Vanta::tr("The game executable is missing: %1").arg(game.executable);
                return {};
            }
            command << executable;
        }
        command << postArgs;
    }

    if (command.isEmpty()) {
        if (error)
            *error = Vanta::tr("The launch command could not be assembled.");
        return {};
    }
    plan.program = command.first();
    command.removeFirst();
    plan.arguments = command;

    plan.workingDirectory = game.effectiveWorkingDirectory();
    if (plan.workingDirectory.isEmpty()) {
        plan.workingDirectory = QFileInfo(executable).absolutePath();
    }
    if (!QFileInfo(plan.workingDirectory).isDir()) {
        if (error)
            *error = Vanta::tr("The working directory does not exist: %1").arg(plan.workingDirectory);
        return {};
    }

    // Gamescope, GameMode and MangoHud wrap the whole command from the outside
    // in, so they sit around the runner instead of inside it. Gamescope is
    // outermost: the overlay and GameMode have to live in the session it
    // creates. These are host programs, so they also go outside a
    // SteamLinuxRuntime wrapper, which is why this runs after the command is
    // complete. A missing binary is a diagnostic, never a failed launch.
    QStringList toolPrefix;
    bool gamescopeApplied = false;
    bool mangoHudApplied = false;
    if (game.gamescopeEnabled(settings)) {
        const QString gamescope = QStandardPaths::findExecutable(QStringLiteral("gamescope"));
        if (gamescope.isEmpty()) {
            plan.diagnostics.append(QStringLiteral(
                "gamescope was requested for this launch, but it was not found on PATH. Launching without it."));
        } else {
            // A game that follows the default inherits the global arguments
            // when it has none of its own. A game that overrides the toggle
            // uses its own field, so turning gamescope on for one game never
            // picks up arguments meant for the default.
            const bool followsDefault = game.gamescopeToggle == ToolToggle::UseDefault;
            const QString configuredArguments = followsDefault && game.gamescopeArguments.trimmed().isEmpty()
                ? settings.defaultGamescopeArguments
                : game.gamescopeArguments;
            QStringList gamescopeArgs = splitArguments(configuredArguments);
            // Vanta adds its own separator, so a trailing one here would end up
            // splitting the command twice.
            if (!gamescopeArgs.isEmpty() && gamescopeArgs.last() == QStringLiteral("--"))
                gamescopeArgs.removeLast();
            toolPrefix << gamescope;
            toolPrefix << gamescopeArgs;
            toolPrefix << QStringLiteral("--");
            gamescopeApplied = true;
        }
    }
    if (game.gameModeEnabled(settings)) {
        const QString gamemode = QStandardPaths::findExecutable(QStringLiteral("gamemoderun"));
        if (gamemode.isEmpty()) {
            plan.diagnostics.append(QStringLiteral(
                "GameMode was requested for this launch, but gamemoderun was not found on PATH. Launching without it."));
        } else {
            toolPrefix << gamemode;
        }
    }
    if (game.mangoHudEnabled(settings)) {
        const QString mangohud = QStandardPaths::findExecutable(QStringLiteral("mangohud"));
        if (mangohud.isEmpty()) {
            plan.diagnostics.append(QStringLiteral(
                "MangoHud was requested for this launch, but mangohud was not found on PATH. Launching without it."));
        } else {
            toolPrefix << mangohud;
            mangoHudApplied = true;
        }
    }
    if (!toolPrefix.isEmpty()) {
        QStringList wrapped = toolPrefix;
        wrapped << plan.program << plan.arguments;
        plan.program = wrapped.first();
        wrapped.removeFirst();
        plan.arguments = wrapped;
        plan.diagnostics.append(QStringLiteral("Tool wrappers: %1").arg(toolPrefix.join(QLatin1Char(' '))));
    }
    if (plan.umuApplied && gamescopeApplied && mangoHudApplied) {
        plan.diagnostics.append(QStringLiteral(
            "MangoHud was requested together with gamescope and umu-launcher. umu-launcher clears "
            "LD_PRELOAD inside a gamescope session, so the overlay may not appear."));
    }

    QStringList preArgs = splitArguments(game.preArguments);
    if (!preArgs.isEmpty()) {
        const QString wrapper = preArgs.first();
        QString resolvedWrapper = QFileInfo(wrapper).isAbsolute()
            ? wrapper : QStandardPaths::findExecutable(wrapper);
        if (resolvedWrapper.isEmpty() || !QFileInfo(resolvedWrapper).isFile()) {
            if (error)
                *error = Vanta::tr("The wrapper command was not found: %1").arg(wrapper);
            return {};
        }
        preArgs.first() = QFileInfo(resolvedWrapper).absoluteFilePath();
        QStringList commandWithWrappers = preArgs;
        commandWithWrappers << plan.program << plan.arguments;
        plan.program = commandWithWrappers.first();
        commandWithWrappers.removeFirst();
        plan.arguments = commandWithWrappers;
    }

    if (plan.onlineFixApplied) {
        plan.diagnostics.append(QStringLiteral("OnlineFix launch configuration enabled for this launch only."));
        plan.diagnostics.append(QStringLiteral("WINEDLLOVERRIDES source: forced DXVK chain, stored overrides, detected modules."));
    }
    if (plan.bepinexApplied && runnerIsWineLike(plan.runner))
        plan.diagnostics.append(QStringLiteral("The BepInEx compatibility override (winhttp=n,b) is included because the user enabled it and BepInEx files were detected."));
    if (!plan.composedOverrides.isEmpty())
        plan.diagnostics.append(QStringLiteral("Composed WINEDLLOVERRIDES: %1").arg(plan.composedOverrides));
    plan.diagnostics.append(QStringLiteral("Runner: %1").arg(runnerName(game.runner)));
    plan.diagnostics.append(QStringLiteral("Working directory: %1").arg(plan.workingDirectory));
    if (!plan.realAppId.isEmpty())
        plan.diagnostics.append(QStringLiteral("Real app id: %1").arg(plan.realAppId));
    if (!plan.fakeAppId.isEmpty())
        plan.diagnostics.append(QStringLiteral("Fake app id: %1").arg(plan.fakeAppId));
    if (!plan.prefixBase.isEmpty())
        plan.diagnostics.append(QStringLiteral("Prefix base: %1").arg(plan.prefixBase));
    plan.diagnostics.append(QStringLiteral("Command: %1 %2").arg(quoted(plan.program), [&plan] {
        QStringList args;
        for (const QString &arg : plan.arguments)
            args.append(quoted(arg));
        return args.join(QLatin1Char(' '));
    }()));
    return plan;
}

LaunchPlan LaunchPlanBuilder::buildInstallerRun(const Game &game, const AppSettings &settings,
                                               const QString &installerPath, bool msi,
                                               const QStringList &arguments, QString *error)
{
    LaunchPlan plan;
    plan.runner = game.runner;
    plan.environment = QProcessEnvironment::systemEnvironment();
    auto setEnvironment = [&plan](const QString &key, const QString &value) {
        plan.environment.insert(key, value);
        plan.environmentOverrides.insert(key, value);
    };

    if (!runnerIsWineLike(game.runner)) {
        if (error)
            *error = Vanta::tr("Installing software in a prefix needs a Wine or Proton game.");
        return {};
    }
    const QFileInfo installerInfo(installerPath);
    if (!installerInfo.exists() || !installerInfo.isFile()) {
        if (error)
            *error = Vanta::tr("The installer is missing: %1").arg(installerPath);
        return {};
    }

    // A Windows installer is given a Windows-style path: the Z: drive maps the
    // Linux root, which is what Steam itself passes to a game's installscript.
    QString windowsPath = installerInfo.absoluteFilePath();
    windowsPath.replace(QLatin1Char('/'), QLatin1Char('\\'));
    windowsPath.prepend(QStringLiteral("Z:"));

    plan.prefixBase = effectivePrefix(game);
    plan.winePrefix = QDir(plan.prefixBase).filePath(QStringLiteral("pfx"));
    plan.workingDirectory = installerInfo.absolutePath();

    QStringList command;
    QString runnerError;
    if (game.runner == RunnerType::Proton) {
        const QString proton = resolveCommand(game.runnerPath, QStringLiteral("proton"), true, &runnerError);
        if (proton.isEmpty()) {
            if (error)
                *error = runnerError.isEmpty() ? Vanta::tr("Proton was not found.") : runnerError;
            return {};
        }
        command << proton << QStringLiteral("run");
        if (msi) {
            // A bare "msiexec" is not resolved and exits 0 without installing
            // anything, so the system binary is addressed through C:. The
            // package itself needs a Windows path for msiexec to open it.
            command << QStringLiteral("C:\\windows\\system32\\msiexec.exe") << QStringLiteral("/package")
                    << windowsPath;
        } else {
            // An EXE is handed over the way a game is: as a Unix path, which the
            // runner converts itself.
            command << installerInfo.absoluteFilePath();
        }
        command << arguments;
        setEnvironment(QStringLiteral("STEAM_COMPAT_DATA_PATH"), plan.prefixBase);
        setEnvironment(QStringLiteral("STEAM_COMPAT_CLIENT_INSTALL_PATH"), SteamIntegration::steamInstallRoot());
        setEnvironment(QStringLiteral("WINEDEBUG"), wineDebugValue(settings.wineLogLevel));
    } else {
        const QString configuredWine = game.runnerPath.trimmed().isEmpty()
            ? settings.customWinePath : game.runnerPath;
        const QString wine = resolveWineCommand(configuredWine, &runnerError);
        if (wine.isEmpty()) {
            if (error)
                *error = runnerError.isEmpty() ? Vanta::tr("Wine was not found.") : runnerError;
            return {};
        }
        command << wine;
        if (msi) {
            // The same full path as the Proton branch: Wine resolves it inside
            // the prefix, and it keeps one documented form for both runners.
            command << QStringLiteral("C:\\windows\\system32\\msiexec.exe") << QStringLiteral("/package")
                    << windowsPath;
        } else {
            command << installerInfo.absoluteFilePath();
        }
        command << arguments;
        setEnvironment(QStringLiteral("WINEPREFIX"), plan.winePrefix);
        setEnvironment(QStringLiteral("WINEDEBUG"), wineDebugValue(settings.wineLogLevel));
    }

    plan.program = command.first();
    command.removeFirst();
    plan.arguments = command;
    plan.diagnostics.append(QStringLiteral("Runner: %1").arg(runnerName(game.runner)));
    plan.diagnostics.append(QStringLiteral("Prefix base: %1").arg(plan.prefixBase));
    return plan;
}

QString LaunchPlan::summary() const
{
    QStringList lines;
    lines.append(QStringLiteral("$ %1 %2").arg(quoted(program), [this] {
        QStringList quotedArgs;
        for (const QString &argument : arguments)
            quotedArgs.append(quoted(argument));
        return quotedArgs.join(QLatin1Char(' '));
    }()));
    lines.append(QStringLiteral("Workdir: %1").arg(workingDirectory));
    if (!diagnostics.isEmpty()) {
        lines.append(QString());
        lines.append(QStringLiteral("Diagnostics:"));
        for (const QString &entry : diagnostics)
            lines.append(QStringLiteral("• %1").arg(entry));
    }
    if (!writtenFiles.isEmpty()) {
        lines.append(QString());
        lines.append(QStringLiteral("Files written for this launch:"));
        for (const QString &file : writtenFiles)
            lines.append(QStringLiteral("• %1").arg(file));
    }
    if (!backups.isEmpty()) {
        lines.append(QString());
        lines.append(QStringLiteral("Backups created:"));
        for (const QString &file : backups)
            lines.append(QStringLiteral("• %1").arg(file));
    }
    lines.append(QString());
    lines.append(environmentSummary());
    return lines.join(QLatin1Char('\n'));
}

QString LaunchPlan::environmentSummary() const
{
    QStringList lines;
    lines.append(QStringLiteral("Environment overrides:"));
    if (environmentOverrides.isEmpty()) {
        lines.append(QStringLiteral("(none)"));
        return lines.join(QLatin1Char('\n'));
    }
    QStringList vars;
    for (auto it = environmentOverrides.constBegin(); it != environmentOverrides.constEnd(); ++it)
        vars.append(QStringLiteral("%1=%2").arg(it.key(), it.value()));
    vars.sort(Qt::CaseInsensitive);
    lines.append(vars);
    return lines.join(QLatin1Char('\n'));
}
