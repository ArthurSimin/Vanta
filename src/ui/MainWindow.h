#pragma once

#include "DesktopShortcut.h"
#include "Game.h"
#include "Gamepad.h"
#include "OnlineFix.h"
#include "Prerequisites.h"
#include "Scanner.h"
#include "StartRequest.h"
#include "Storage.h"
#include "Library.h"
#include "ScanController.h"
#include "Launcher.h"
#include "ThemeManager.h"
#include "UpdateChecker.h"

#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QStringList>

class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QToolButton;
class QFrame;
class LibraryView;
class Sidebar;
class TutorialOverlay;
class BigPictureView;
class LaunchProgressDialog;
class SteamPrecondition;
class CoverFetcher;
class GameSelectionBar;
class UpdateBanner;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(const QStringList &startupWarnings = QStringList(), QWidget *parent = nullptr);
    ~MainWindow() override;

    // Adds each file with the defaults from Settings, without opening the
    // editor. Files already in the library are pointed out, not duplicated.
    void quickAddFiles(const QStringList &files);
    // Handles a second start that was redirected to this window.
    void openFromAnotherStart(const StartRequest &request);
    // Does what this start of Vanta was asked to do on the command line.
    void handleStartRequest(const StartRequest &request);

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void buildUi();
    void buildHeader();
    void buildContent();
    void buildMenus();
    void buildFilterMenu();
    void connectSignals();
    void restoreState();
    void saveWindowState();
    void storeWindowGeometry(AppSettings &settings) const;
    void toggleBigPicture();
    void enterBigPicture();
    void leaveBigPicture();
    void refreshBigPicture();
    void handleGamepad(GamepadAction action);
    // Starts the game, or asks before stopping one that is running.
    void activateFromBigPicture(const QString &gameId);

    void refreshLibrary();
    void refreshLibraryImmediately();
    void refreshSidebar();
    void refreshStatus();
    void refreshIcons();
    // Re-applies translated text to the widgets that outlive the settings
    // dialog, so a language change lands without a restart.
    void retranslateUi();
    void refreshSelectionBar();
    void updateFilterLabel();
    void applyFilter();
    void persistFilterList();
    QList<Game> filteredGames() const;
    bool matchesFilter(const Game &game) const;
    bool matchesSearch(const Game &game) const;
    void sortGames(QList<Game> &games) const;
    void scheduleAutoScan();

    void selectFilter(const QString &id);
    void openAddDialog();
    void openQuickAdd();
    // Scan and cover lookup for entries that just joined the library.
    void prepareAddedGames(const QList<Game> &games);
    void fetchCoverForGame(const QString &gameId, const QString &gameName);
    void chooseCoverArt(const QString &gameId);
    void openEditDialog(const QString &gameId);
    void storeProfiles(const QList<ConfigProfile> &profiles);
    void applyProfile(const QString &gameId, const QString &profileName);
    void openDetailsDialog(const QString &gameId);
    void openOnlineFixDialog(const QString &gameId);
    void openModManager(const QString &gameId);
    void openLogs(const QString &gameId, const QString &path = QString());
    void openLogsForSelection();
    void openSettingsDialog();
    // Brings the window in line with the stored settings after they changed.
    void applyStoredSettings(const QString &previousLanguage);
    void backUpLibrary();
    void restoreLibrary();
    void openAboutDialog();
    void openRunnerInstallDialog();
    void openLibraryImportDialog();
    void handleGamesImported(const QList<Game> &imported);
    void fetchMissingCovers();
    void checkForUpdates(bool manual);
    void handleUpdateAvailable(const UpdateRelease &release, const QString &currentVersion);
    void openUpdatePage(const QString &url);
    void showContextMenu(const QString &gameId, const QPoint &globalPosition);
    void showTutorial(int startIndex = 0);
    void showTutorialSteps();

    void requestLaunch(const QString &gameId, bool applyOnlineFix = false);
    void requestStop(const QString &gameId);
    void beginOnlineFixLaunch(const QString &gameId);
    void continueLaunchWithPolicy(const QString &gameId, const OnlineFixInfo &info, bool applyFix);
    void runSteamPrecondition();
    void startSteamAndWait();
    void applyPatchesAndLaunch();
    void performLaunch();
    void abortLaunch(const QString &message, const QString &detail = QString());
    void closeLaunchDialog();
    void createLaunchDialog(const QString &gameId, const QString &gameName);
    void updateRunningState();
    void handleGameFinished(const QString &gameId, qint64 elapsedSeconds, int exitCode,
                            bool crashed, bool stopped, const QString &diagnostic,
                            const QString &logPath);
    void showDiagnostics(const QString &title, const QString &message, const QString &detail);

    // Offers to run the installers a game ships for a runtime its prefix is
    // missing. The queue runs one installer at a time and reports each attempt.
    void offerMissingRuntimes(const Game &game, const QVector<RuntimeKind> &detected,
                              const QVector<RuntimeInstaller> &installers);
    void startNextRuntimeInstaller();
    void handleRuntimeInstallerFinished(bool ok, int exitCode, const QString &summary,
                                        const QString &output);

    void scanGame(const QString &gameId, bool force);
    void scanLibrary(bool force);
    void toggleFavorite(const QString &gameId);
    void setCategory(const QString &gameId, const QString &category, bool member);
    void addToNewCategory(const QString &gameId);
    void removeGame(const QString &gameId);
    void createShortcut(const QString &gameId, DesktopShortcut::Location location);
    void openGameFolder(const QString &gameId);
    void openGamePrefix(const QString &gameId);
    void showGameInFileManager(const QString &path);
    void setStatusMessage(const QString &message, int timeoutMs = 6000);
    void warn(const QString &message);
    OnlineFixInfo onlineFixInfoFor(const Game &game) const;

    Storage m_storage;
    GameLibrary m_library;
    ScanController m_scanner;
    ThemeManager m_theme;
    GameLauncher m_launcher;

    Sidebar *m_sidebar = nullptr;
    LibraryView *m_libraryView = nullptr;
    GameSelectionBar *m_selectionBar = nullptr;
    QFrame *m_header = nullptr;
    QFrame *m_searchContainer = nullptr;
    QLineEdit *m_searchField = nullptr;
    QToolButton *m_filterButton = nullptr;
    QToolButton *m_searchClearButton = nullptr;
    QToolButton *m_viewOptionsButton = nullptr;
    QToolButton *m_viewMenuButton = nullptr;
    QToolButton *m_addButton = nullptr;
    QToolButton *m_addMenuButton = nullptr;
    QToolButton *m_mainMenuButton = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_runningLabel = nullptr;
    TutorialOverlay *m_tutorial = nullptr;
    // Covers the window while files are dragged over it.
    QLabel *m_dropOverlay = nullptr;
    BigPictureView *m_bigPicture = nullptr;
    Gamepad *m_gamepad = nullptr;
    Qt::WindowStates m_stateBeforeBigPicture;
    UpdateBanner *m_updateBanner = nullptr;
    UpdateChecker m_updateChecker;
    // Set once the user dismisses the banner, so a periodic check cannot bring
    // the same notification back in the same session.
    bool m_updateDismissed = false;
    bool m_updateCheckManual = false;

    QMenu *m_filterMenu = nullptr;
    QMenu *m_addMenu = nullptr;
    QMenu *m_viewMenu = nullptr;
    QMenu *m_mainMenu = nullptr;

    QString m_filterId = QStringLiteral("library.games");
    QString m_searchText;
    QString m_statusMessage;
    int m_statusMessageSerial = 0;
    CompatibilityFilter m_compatibilityFilter = CompatibilityFilter::All;
    InstallFilter m_installFilter = InstallFilter::All;
    bool m_favoritesOnly = false;
    // Persisted filter list; the members mirror AppSettings so the menu can be
    // rebuilt without re-reading settings on every toggle.
    bool m_hideNeedsAttention = false;
    QStringList m_hiddenRunners;
    // Warnings from the early settings load in main(), kept so a corrupt
    // settings file quarantined before MainWindow existed is still reported.
    QStringList m_startupWarnings;
    bool m_scannedOnce = false;
    QSet<QString> m_running;
    QString m_selectedGameId;

    QPointer<LaunchProgressDialog> m_launchDialog;
    QPointer<LaunchProgressDialog> m_runtimeDialog;
    RuntimeInstallerRunner *m_runtimeRunner = nullptr;
    QString m_runtimeGameId;
    // Everything the installers have printed so far, so starting the next one
    // does not hide why an earlier one failed. It is the only place the
    // installer output appears; there is no log file behind it.
    QString m_runtimeInstallerLog;
    QVector<RuntimeInstaller> m_pendingRuntimeInstallers;
    int m_runtimeInstallerIndex = 0;
    bool m_runtimeInstallerFailed = false;
    bool m_runtimeCancelled = false;
    QPointer<SteamPrecondition> m_steamPrecondition;
    CoverFetcher *m_coverFetcher = nullptr;
    QString m_pendingGameId;
    // Set while the artwork picker is open, so the artwork signal knows which
    // library entry the chosen image belongs to.
    QString m_pendingPickGameId;
    QString m_pendingPickName;
    // Where the last Quick Add picker was, so adding several games from one
    // folder does not start at the home folder every time.
    QString m_quickAddDirectory;
    OnlineFixInfo m_pendingInfo;
    bool m_pendingApplyFix = false;
    bool m_pendingUmuPrompted = false;
    bool m_pendingSteamSkipped = false;
    QStringList m_pendingDiagnostics;
    bool m_launchCancelled = false;
    QTimer *m_refreshTimer = nullptr;
    bool m_shuttingDown = false;
};
