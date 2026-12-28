#include "MainWindow.h"
#include "AboutDialog.h"
#include "AddEditDialog.h"
#include "BepInEx.h"
#include "BigPictureView.h"
#include "Common.h"
#include "GameDetailsDialog.h"
#include "I18n.h"
#include "IconFactory.h"
#include "LaunchLogs.h"
#include "LaunchPlan.h"
#include "LaunchProgressDialog.h"
#include "LibraryBackup.h"
#include "LibraryView.h"
#include "LogsDialog.h"
#include "ModManagerDialog.h"
#include "OnlineFixDialog.h"
#include "Prerequisites.h"
#include "QuickAdd.h"
#include "RunnerDetector.h"
#include "RunnerInstallDialog.h"
#include "SettingsDialog.h"
#include "Sidebar.h"
#include "SteamPrecondition.h"
#include "SteamPromptDialog.h"
#include "CoverFetcher.h"
#include "CoverPickerDialog.h"
#include "GameSelectionBar.h"
#include "LibraryImportDialog.h"
#include "TutorialOverlay.h"
#include "UmuInstallDialog.h"
#include "UmuLauncher.h"
#include "UpdateBanner.h"
#include "Version.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QMimeData>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int kSidebarWidth = 232;
}

MainWindow::MainWindow(const QStringList &startupWarnings, QWidget *parent)
    : QMainWindow(parent)
    , m_library(m_storage)
    , m_scanner(m_storage, m_library)
    , m_launcher(this)
    , m_startupWarnings(startupWarnings)
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("Vanta"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/vanta.svg")));
    setMinimumSize(940, 620);
    resize(1240, 800);

    buildUi();
    buildMenus();
    connectSignals();
    restoreState();

    m_coverFetcher = new CoverFetcher(this);
    connect(m_coverFetcher, &CoverFetcher::resolved, this,
            [this](const QString &gameId, const QString &matchedName, int score) {
                const Game game = m_library.gameById(gameId);
                if (!game.id.isEmpty()) {
                    setStatusMessage(Vanta::tr("SteamGridDB matched “%1” to “%2” (%3%).")
                                         .arg(game.name, matchedName)
                                         .arg(score),
                                     9000);
                }
            });
    connect(m_coverFetcher, &CoverFetcher::finished, this,
            [this](const QString &gameId, const QString &coverPath) {
                bool found = false;
                Game game = m_library.gameById(gameId, &found);
                if (!found)
                    return;
                game.coverPath = coverPath;
                game.modifiedAt = QDateTime::currentDateTime();
                if (m_library.updateGame(game)) {
                    refreshLibrary();
                    setStatusMessage(Vanta::tr("Fetched cover art for %1.").arg(game.name));
                }
            });
    connect(m_coverFetcher, &CoverFetcher::failed, this,
            [this](const QString &gameId, const QString &message) {
                const Game game = m_library.gameById(gameId);
                if (!game.id.isEmpty())
                    setStatusMessage(Vanta::tr("No cover art for %1: %2").arg(game.name, message), 9000);
            });
    connect(m_coverFetcher, &CoverFetcher::artworksListed, this,
            [this](const QString &gameId, const QString &matchedName, const QList<CoverArt> &artworks) {
                if (m_pendingPickGameId != gameId)
                    return;
                const QString gameName = m_pendingPickName;
                m_pendingPickGameId.clear();
                m_pendingPickName.clear();

                CoverPickerDialog picker(gameName, matchedName, artworks, &m_theme, this);
                const auto thumbConnection = connect(m_coverFetcher, &CoverFetcher::thumbnailReady,
                                                     &picker, &CoverPickerDialog::applyThumbnail);
                for (const CoverArt &art : artworks)
                    m_coverFetcher->downloadThumbnail(art.gridId, art.thumbUrl);

                const int result = picker.exec();
                disconnect(thumbConnection);
                if (result != QDialog::Accepted) {
                    // The picker suspends the automatic queue while it is open;
                    // covers waiting behind it have to resume either way.
                    m_coverFetcher->resumeQueue();
                    return;
                }
                const CoverArt chosen = picker.selectedArt();
                if (chosen.fullUrl.isEmpty()) {
                    m_coverFetcher->resumeQueue();
                    return;
                }
                setStatusMessage(Vanta::tr("Downloading the selected artwork…"));
                m_coverFetcher->downloadCoverArt(gameId, chosen);
            });

    m_scanner.loadCache();
    refreshLibrary();
    refreshIcons();
    updateRunningState();

    if (!m_library.loadWarnings().isEmpty() || !m_startupWarnings.isEmpty()) {
        QStringList warnings = m_startupWarnings;
        warnings.append(m_library.loadWarnings());
        setStatusMessage(warnings.join(QStringLiteral(" ")), 12000);
    }

    QTimer::singleShot(400, this, [this] {
        if (!m_library.settings().tutorialCompleted && !m_bigPicture->isVisible())
            showTutorial(0);
        scheduleAutoScan();
    });

    // Check once per run, a moment after start-up so the window is painted and
    // the status line is not fighting the first paint.
    QTimer::singleShot(2500, this, [this] { checkForUpdates(false); });
}

MainWindow::~MainWindow()
{
    m_shuttingDown = true;
    if (m_steamPrecondition) {
        m_steamPrecondition->cancel();
        m_steamPrecondition->deleteLater();
        m_steamPrecondition = nullptr;
    }
    m_launcher.shutdown();
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("centralWidget"));
    auto *root = new QGridLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *wordmark = new QLabel(central);
    wordmark->setObjectName(QStringLiteral("sidebarWordmark"));
    wordmark->setAccessibleName(QStringLiteral("Vanta"));
    wordmark->setContentsMargins(16, 0, 16, 0);
    wordmark->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    wordmark->setPixmap(Icons::bannerPixmap(48, devicePixelRatioF()));
    root->addWidget(wordmark, 0, 0);

    buildHeader();
    root->addWidget(m_header, 0, 1);
    auto *headerDivider = new QFrame(central);
    headerDivider->setObjectName(QStringLiteral("separator"));
    headerDivider->setFixedHeight(1);
    root->addWidget(headerDivider, 1, 0, 1, 2);

    m_sidebar = new Sidebar(&m_theme, central);
    m_sidebar->setFixedWidth(kSidebarWidth);
    root->addWidget(m_sidebar, 2, 0);

    auto *contentArea = new QWidget(central);
    contentArea->setObjectName(QStringLiteral("contentArea"));
    auto *contentLayout = new QVBoxLayout(contentArea);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    m_updateBanner = new UpdateBanner(&m_theme, contentArea);
    m_updateBanner->setVisible(false);
    contentLayout->addWidget(m_updateBanner);

    buildContent();
    contentLayout->addWidget(m_libraryView, 1);

    m_selectionBar = new GameSelectionBar(&m_theme, contentArea);
    contentLayout->addWidget(m_selectionBar);
    connect(m_selectionBar, &GameSelectionBar::launchRequested, this,
            [this](const QString &gameId, bool applyOnlineFix) {
                requestLaunch(gameId, applyOnlineFix);
            });
    connect(m_selectionBar, &GameSelectionBar::stopRequested, this, &MainWindow::requestStop);
    connect(m_selectionBar, &GameSelectionBar::menuRequested, this, &MainWindow::showContextMenu);

    auto *statusBarArea = new QWidget(contentArea);
    statusBarArea->setObjectName(QStringLiteral("statusBarArea"));
    auto *statusLayout = new QHBoxLayout(statusBarArea);
    statusLayout->setContentsMargins(24, 6, 24, 6);
    statusLayout->setSpacing(10);
    m_statusLabel = new QLabel(statusBarArea);
    m_statusLabel->setProperty("class", QStringLiteral("muted"));
    statusLayout->addWidget(m_statusLabel, 1);
    m_runningLabel = new QLabel(statusBarArea);
    m_runningLabel->setProperty("class", QStringLiteral("muted"));
    statusLayout->addWidget(m_runningLabel, 0, Qt::AlignRight);
    contentLayout->addWidget(statusBarArea);
    statusBarArea->hide();

    root->addWidget(contentArea, 2, 1);
    root->setColumnStretch(1, 1);
    root->setRowStretch(2, 1);
    setCentralWidget(central);

    m_tutorial = new TutorialOverlay(&m_theme, central);
    m_tutorial->setGeometry(central->rect());

    m_dropOverlay = new QLabel(Vanta::tr("Drop executables here to add them"), central);
    m_dropOverlay->setObjectName(QStringLiteral("dropOverlay"));
    m_dropOverlay->setAlignment(Qt::AlignCenter);
    // The drag has to keep reaching the window underneath.
    m_dropOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dropOverlay->hide();
    m_bigPicture = new BigPictureView(&m_theme, central);
    connect(m_bigPicture, &BigPictureView::exitRequested, this, &MainWindow::leaveBigPicture);
    connect(m_bigPicture, &BigPictureView::activated, this, &MainWindow::activateFromBigPicture);
    connect(m_bigPicture, &BigPictureView::favoriteRequested, this, &MainWindow::toggleFavorite);
    m_gamepad = new Gamepad(this);
    connect(m_gamepad, &Gamepad::connectedChanged, m_bigPicture, &BigPictureView::setControllerConnected);
    // Queued, because an action can open a dialog and the controller has to
    // keep working inside it.
    connect(m_gamepad, &Gamepad::action, this, &MainWindow::handleGamepad, Qt::QueuedConnection);

    setAcceptDrops(true);
    // A line edit takes a dropped file as text.
    m_searchField->setAcceptDrops(false);
}

void MainWindow::buildHeader()
{
    m_header = new QFrame;
    m_header->setObjectName(QStringLiteral("contentHeader"));
    auto *layout = new QVBoxLayout(m_header);
    layout->setContentsMargins(24, 16, 24, 16);
    layout->setSpacing(12);

    auto *topRow = new QHBoxLayout;
    topRow->setSpacing(8);

    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    m_titleLabel = new QLabel(Vanta::tr("All games"), m_header);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPixelSize(23);
    titleFont.setWeight(QFont::DemiBold);
    m_titleLabel->setFont(titleFont);
    titles->addWidget(m_titleLabel);
    m_subtitleLabel = new QLabel(m_header);
    m_subtitleLabel->setProperty("class", QStringLiteral("muted"));
    titles->addWidget(m_subtitleLabel);
    topRow->addLayout(titles, 1);

    m_searchContainer = new QFrame(m_header);
    m_searchContainer->setObjectName(QStringLiteral("searchContainer"));
    m_searchContainer->setFixedHeight(36);
    m_searchContainer->setMinimumWidth(176);
    m_searchContainer->setMaximumWidth(300);
    auto *searchLayout = new QHBoxLayout(m_searchContainer);
    searchLayout->setContentsMargins(10, 0, 4, 0);
    searchLayout->setSpacing(6);

    auto *searchIcon = new QLabel(m_searchContainer);
    searchIcon->setObjectName(QStringLiteral("searchIcon"));
    searchIcon->setFixedSize(16, 16);
    searchLayout->addWidget(searchIcon);
    searchIcon->setAttribute(Qt::WA_TransparentForMouseEvents);

    m_searchField = new QLineEdit(m_searchContainer);
    m_searchField->setObjectName(QStringLiteral("searchField"));
    m_searchField->setPlaceholderText(Vanta::tr("Search your library…"));
    m_searchField->setAccessibleName(m_searchField->placeholderText());
    searchLayout->addWidget(m_searchField, 1);
    connect(qApp, &QApplication::focusChanged, m_searchContainer, [this](QWidget *, QWidget *current) {
        const bool focused = current == m_searchField || current == m_searchClearButton;
        if (m_searchContainer->property("searchFocused").toBool() == focused)
            return;
        m_searchContainer->setProperty("searchFocused", focused);
        m_searchContainer->style()->unpolish(m_searchContainer);
        m_searchContainer->style()->polish(m_searchContainer);
    });

    m_searchClearButton = new QToolButton(m_searchContainer);
    m_searchClearButton->setObjectName(QStringLiteral("searchClearButton"));
    m_searchClearButton->setCursor(Qt::PointingHandCursor);
    m_searchClearButton->setToolTip(Vanta::tr("Clear the search"));
    m_searchClearButton->setIconSize(QSize(13, 13));
    m_searchClearButton->setFixedSize(24, 24);
    m_searchClearButton->setVisible(false);
    connect(m_searchClearButton, &QToolButton::clicked, this, [this] {
        m_searchField->clear();
        m_searchField->setFocus(Qt::OtherFocusReason);
    });
    searchLayout->addWidget(m_searchClearButton);
    topRow->addWidget(m_searchContainer, 1, Qt::AlignVCenter);

    m_filterButton = new QToolButton(m_header);
    m_filterButton->setObjectName(QStringLiteral("filterButton"));
    m_filterButton->setPopupMode(QToolButton::InstantPopup);
    m_filterButton->setCursor(Qt::PointingHandCursor);
    m_filterButton->setToolTip(Vanta::tr("Filters"));
    m_filterButton->setIconSize(QSize(17, 17));
    m_filterButton->setFixedSize(36, 36);
    topRow->addWidget(m_filterButton, 0, Qt::AlignVCenter);

    auto *addGroup = new QWidget(m_header);
    auto *addLayout = new QHBoxLayout(addGroup);
    addLayout->setContentsMargins(0, 0, 0, 0);
    addLayout->setSpacing(0);
    m_addButton = new QToolButton(addGroup);
    m_addButton->setObjectName(QStringLiteral("addGameButton"));
    m_addButton->setCursor(Qt::PointingHandCursor);
    m_addButton->setToolTip(Vanta::tr("Add game (Ctrl+N)"));
    m_addButton->setText(Vanta::tr("Add game"));
    m_addButton->setFixedHeight(36);
    m_addButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    addLayout->addWidget(m_addButton);
    m_addMenuButton = new QToolButton(addGroup);
    m_addMenuButton->setObjectName(QStringLiteral("addMenuButton"));
    m_addMenuButton->setCursor(Qt::PointingHandCursor);
    m_addMenuButton->setPopupMode(QToolButton::InstantPopup);
    m_addMenuButton->setIconSize(QSize(13, 13));
    m_addMenuButton->setToolTip(Vanta::tr("Quick add and other ways to add games"));
    m_addMenuButton->setAccessibleName(m_addMenuButton->toolTip());
    m_addMenuButton->setFixedSize(24, 36);
    addLayout->addWidget(m_addMenuButton);

    auto *viewGroup = new QWidget(m_header);
    auto *viewLayout = new QHBoxLayout(viewGroup);
    viewLayout->setContentsMargins(0, 0, 0, 0);
    viewLayout->setSpacing(0);
    m_viewOptionsButton = new QToolButton(viewGroup);
    m_viewOptionsButton->setObjectName(QStringLiteral("viewOptionsButton"));
    m_viewOptionsButton->setCursor(Qt::PointingHandCursor);
    m_viewOptionsButton->setToolTip(Vanta::tr("Change view"));
    m_viewOptionsButton->setIconSize(QSize(17, 17));
    m_viewOptionsButton->setFixedSize(36, 36);
    viewLayout->addWidget(m_viewOptionsButton);
    m_viewMenuButton = new QToolButton(viewGroup);
    m_viewMenuButton->setObjectName(QStringLiteral("viewMenuButton"));
    m_viewMenuButton->setCursor(Qt::PointingHandCursor);
    m_viewMenuButton->setPopupMode(QToolButton::InstantPopup);
    m_viewMenuButton->setIconSize(QSize(13, 13));
    m_viewMenuButton->setToolTip(Vanta::tr("View options"));
    m_viewMenuButton->setFixedSize(24, 36);
    viewLayout->addWidget(m_viewMenuButton);
    topRow->addWidget(viewGroup, 0, Qt::AlignVCenter);

    m_mainMenuButton = new QToolButton(m_header);
    m_mainMenuButton->setObjectName(QStringLiteral("mainMenuButton"));
    m_mainMenuButton->setCursor(Qt::PointingHandCursor);
    m_mainMenuButton->setPopupMode(QToolButton::InstantPopup);
    m_mainMenuButton->setIconSize(QSize(17, 17));
    m_mainMenuButton->setToolTip(Vanta::tr("More actions"));
    m_mainMenuButton->setFixedSize(36, 36);
    topRow->addWidget(m_mainMenuButton, 0, Qt::AlignVCenter);
    topRow->addWidget(addGroup, 0, Qt::AlignVCenter);

    layout->addLayout(topRow);
}

void MainWindow::buildContent()
{
    m_libraryView = new LibraryView(&m_theme);
}

void MainWindow::buildMenus()
{
    m_filterMenu = new QMenu(this);
    m_filterMenu->setObjectName(QStringLiteral("filterPopup"));
    m_filterButton->setMenu(m_filterMenu);

    m_addMenu = new QMenu(this);
    m_addMenu->setObjectName(QStringLiteral("addMenu"));
    m_addMenuButton->setMenu(m_addMenu);

    m_viewMenu = new QMenu(this);
    m_viewMenu->setObjectName(QStringLiteral("viewMenu"));
    m_viewMenuButton->setMenu(m_viewMenu);

    m_mainMenu = new QMenu(this);
    m_mainMenu->setObjectName(QStringLiteral("mainMenu"));
    m_mainMenuButton->setMenu(m_mainMenu);
}

void MainWindow::connectSignals()
{
    connect(m_sidebar, &Sidebar::filterSelected, this, &MainWindow::selectFilter);
    connect(m_sidebar, &Sidebar::settingsRequested, this, &MainWindow::openSettingsDialog);
    connect(m_sidebar, &Sidebar::tutorialRequested, this, [this] { showTutorial(0); });
    connect(m_sidebar, &Sidebar::aboutRequested, this, &MainWindow::openAboutDialog);
    connect(m_sidebar, &Sidebar::collapsedGroupsChanged, this, [this](const QJsonObject &collapsed) {
        AppSettings settings = m_library.settings();
        if (!settings.rememberCollapsedGroups)
            return;
        settings.collapsedGroups = collapsed;
        m_library.updateSettings(settings);
    });

    connect(m_libraryView, &LibraryView::gameActivated, this,
            [this](const QString &gameId) { requestLaunch(gameId); });
    connect(m_libraryView, &LibraryView::gameSelected, this, [this](const QString &gameId) {
        m_selectedGameId = gameId;
        m_sidebar->setCurrentItem(m_filterId);
        refreshSelectionBar();
    });
    connect(m_libraryView, &LibraryView::contextMenuRequested, this, &MainWindow::showContextMenu);
    connect(m_libraryView, &LibraryView::addRequested, this, &MainWindow::openAddDialog);
    connect(m_libraryView, &LibraryView::importRequested, this, &MainWindow::openLibraryImportDialog);
    connect(m_libraryView, &LibraryView::clearFiltersRequested, this, [this] {
        m_searchField->clear();
        m_compatibilityFilter = CompatibilityFilter::All;
        m_installFilter = InstallFilter::All;
        m_favoritesOnly = false;
        m_hideNeedsAttention = false;
        m_hiddenRunners.clear();
        buildFilterMenu();
        persistFilterList();
        selectFilter(QStringLiteral("library.games"));
    });

    connect(m_addButton, &QToolButton::clicked, this, &MainWindow::openAddDialog);
    auto *find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, [this] {
        // The field is covered then, and would swallow the arrow keys.
        if (m_bigPicture->isVisible())
            return;
        m_searchField->setFocus(Qt::ShortcutFocusReason);
        m_searchField->selectAll();
    });
    auto *clearSearch = new QShortcut(QKeySequence(Qt::Key_Escape), m_searchField);
    clearSearch->setContext(Qt::WidgetShortcut);
    connect(clearSearch, &QShortcut::activated, m_searchField, &QLineEdit::clear);
    auto *add = new QShortcut(QKeySequence::New, this);
    connect(add, &QShortcut::activated, this, &MainWindow::openAddDialog);
    auto *bigPicture = new QShortcut(QKeySequence(Qt::Key_F11), this);
    connect(bigPicture, &QShortcut::activated, this, &MainWindow::toggleBigPicture);
    auto *quickAdd = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), this);
    connect(quickAdd, &QShortcut::activated, this, &MainWindow::openQuickAdd);
    connect(m_searchField, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_searchText = text;
        if (m_searchClearButton)
            m_searchClearButton->setVisible(!text.isEmpty());
        applyFilter();
    });
    connect(m_viewOptionsButton, &QToolButton::clicked, this, [this] {
        AppSettings settings = m_library.settings();
        settings.viewMode = settings.viewMode == ViewMode::Grid ? ViewMode::List : ViewMode::Grid;
        m_library.updateSettings(settings);
        m_libraryView->setViewMode(settings.viewMode);
        refreshIcons();
    });

    connect(&m_library, &GameLibrary::gamesChanged, this, &MainWindow::refreshLibrary);
    connect(&m_library, &GameLibrary::gameChanged, this, [this](const QString &) { refreshLibrary(); });
    connect(&m_library, &GameLibrary::settingsChanged, this, [this] {
        m_libraryView->setViewMode(m_library.settings().viewMode);
        m_libraryView->setCoverSize(m_library.settings().coverSize);
        m_libraryView->setShowBadges(m_library.settings().showBadges);
        m_libraryView->setAnimationsEnabled(m_library.settings().animations);
        applyFilter();
    });
    connect(&m_library, &GameLibrary::saveError, this, [this](const QString &message) {
        warn(message);
    });

    connect(&m_scanner, &ScanController::scanStarted, this, [this](const QString &gameId) {
        Q_UNUSED(gameId);
        refreshStatus();
    });
    connect(&m_scanner, &ScanController::scanFinished, this, [this](const QString &gameId, const ScanResult &result) {
        bool found = false;
        Game game = m_library.gameById(gameId, &found);
        if (found) {
            // The start-up scan mostly returns cached results. Saving those
            // would rewrite the whole library once per game for nothing.
            const QJsonObject before = game.toJson();
            GameScanner::applyResultToGame(game, result);
            if (game.toJson() != before)
                m_library.updateGame(game);
        }
        refreshStatus();
    });
    connect(&m_scanner, &ScanController::warning, this, [this](const QString &message) {
        setStatusMessage(message, 12000);
    });

    connect(&m_theme, &ThemeManager::themeChanged, this, &MainWindow::refreshIcons);
    connect(&m_theme, &ThemeManager::themeChanged, this, [this] {
        m_sidebar->refreshTheme();
        m_libraryView->refreshTheme();
        refreshStatus();
    });
    connect(&m_theme, &ThemeManager::animationsChanged, this, [this](bool enabled) {
        m_libraryView->setAnimationsEnabled(enabled);
    });

    connect(&m_launcher, &GameLauncher::gameStarted, this, [this](const QString &gameId, const QDateTime &) {
        Q_UNUSED(gameId);
        closeLaunchDialog();
        updateRunningState();
        setStatusMessage(Vanta::tr("Game started."));
    });
    // The process exited but the prefix may still be shutting down. Clearing the
    // running state here is what makes a game the user closed themselves stop
    // showing Stop immediately.
    connect(&m_launcher, &GameLauncher::gameExited, this, [this](const QString &gameId) {
        Q_UNUSED(gameId);
        updateRunningState();
    });
    connect(&m_launcher, &GameLauncher::launchFailed, this,
            [this](const QString &gameId, const QString &message, const QString &diagnostic,
                   const QString &logPath) {
        updateRunningState();
        if (m_launchDialog) {
            m_launchDialog->setLogPath(logPath);
            m_launchDialog->showFailure(message);
            return;
        }
        if (logPath.isEmpty()) {
            showDiagnostics(Vanta::tr("Launch failed"), message, diagnostic);
            return;
        }
        // The launch dialog is already gone, so offer the log directly instead
        // of a diagnostic box that duplicates what the log records.
        const auto reply = QMessageBox::question(
            this, Vanta::tr("Launch failed"),
            Vanta::tr("%1\n\nThe launch log has the full command and any output from the process. "
                           "Open it now?").arg(message),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (reply == QMessageBox::Yes)
            openLogs(gameId, logPath);
    });
    connect(&m_launcher, &GameLauncher::gameStopping, this, [this](const QString &gameId) {
        Q_UNUSED(gameId);
        setStatusMessage(Vanta::tr("Stopping the game…"), 15000);
        updateRunningState();
    });
    connect(&m_launcher, &GameLauncher::gameFinished, this, &MainWindow::handleGameFinished);

    m_runtimeRunner = new RuntimeInstallerRunner(this);
    connect(m_runtimeRunner, &RuntimeInstallerRunner::finished, this,
            &MainWindow::handleRuntimeInstallerFinished);

    connect(&m_updateChecker, &UpdateChecker::updateAvailable, this, &MainWindow::handleUpdateAvailable);
    connect(&m_updateChecker, &UpdateChecker::upToDate, this, [this](const QString &) {
        if (m_updateCheckManual)
            setStatusMessage(Vanta::tr("Vanta is up to date."));
    });
    connect(&m_updateChecker, &UpdateChecker::checkSkipped, this, [this](const QString &) {
        // No request was made, so saying "up to date" would be a claim Vanta
        // cannot support. A development build has no release to compare against.
        if (m_updateCheckManual)
            setStatusMessage(Vanta::tr("This build has no release version, so updates cannot be checked."));
    });
    connect(&m_updateChecker, &UpdateChecker::checkFailed, this, [this](const QString &message) {
        // A failed check is not something the user has to fix, so it stays a
        // status line instead of a dialog, and only when the check was asked for.
        if (m_updateCheckManual)
            setStatusMessage(Vanta::tr("The update check failed. %1").arg(message), 9000);
    });
    connect(m_updateBanner, &UpdateBanner::openReleaseRequested, this, &MainWindow::openUpdatePage);
    connect(m_updateBanner, &UpdateBanner::dismissed, this, [this] { m_updateDismissed = true; });
}

void MainWindow::restoreState()
{
    const AppSettings &settings = m_library.settings();
    m_theme.setAnimationsEnabled(settings.animations);
    m_theme.setChoice(settings.theme);
    m_theme.apply();

    m_libraryView->setViewMode(settings.viewMode);
    m_libraryView->setCoverSize(settings.coverSize);
    m_libraryView->setShowBadges(settings.showBadges);
    m_libraryView->setAnimationsEnabled(settings.animations);
    m_sidebar->setCollapsedGroups(settings.rememberCollapsedGroups ? settings.collapsedGroups : QJsonObject());

    if (settings.rememberSidebarSelection && !settings.lastSidebarItem.isEmpty())
        m_filterId = settings.lastSidebarItem;
    // Source, runner and platform rows only exist once the sidebar knows the
    // games, so checking earlier would discard every remembered one.
    m_sidebar->setGames(m_library.games());
    if (m_sidebar->targetFor(m_filterId) == nullptr)
        m_filterId = QStringLiteral("library.games");
    m_sidebar->setCurrentItem(m_filterId);

    // The filter list is part of the saved state, so the menu has to reflect
    // what was persisted rather than the defaults buildMenus() installed.
    m_hideNeedsAttention = settings.hideNeedsAttention;
    m_hiddenRunners = settings.hiddenRunners;
    buildFilterMenu();

    if (!settings.windowGeometry.isEmpty())
        restoreGeometry(settings.windowGeometry);
    if (settings.windowMaximized)
        showMaximized();
}

void MainWindow::storeWindowGeometry(AppSettings &settings) const
{
    // Big picture stored the normal window's state on the way in.
    if (m_bigPicture->isVisible())
        return;
    settings.windowGeometry = saveGeometry();
    settings.windowMaximized = isMaximized();
}

void MainWindow::saveWindowState()
{
    AppSettings settings = m_library.settings();
    storeWindowGeometry(settings);
    settings.lastSidebarItem = m_filterId;
    m_library.updateSettings(settings);
}

void MainWindow::toggleBigPicture()
{
    if (m_bigPicture->isVisible())
        leaveBigPicture();
    else
        enterBigPicture();
}

void MainWindow::enterBigPicture()
{
    // The introduction covers the same area and has to be finished first.
    if (m_bigPicture->isVisible() || m_tutorial->isVisible())
        return;
    saveWindowState();
    m_stateBeforeBigPicture = windowState() & ~Qt::WindowMinimized;
    m_bigPicture->setGeometry(centralWidget()->rect());
    m_bigPicture->show();
    m_bigPicture->raise();
    m_bigPicture->setFocus();
    refreshBigPicture();
    m_gamepad->start();
    setWindowState(m_stateBeforeBigPicture | Qt::WindowFullScreen);
}

void MainWindow::leaveBigPicture()
{
    if (!m_bigPicture->isVisible())
        return;
    m_gamepad->stop();
    const QString gameId = m_bigPicture->currentGameId();
    m_bigPicture->hide();
    setWindowState(m_stateBeforeBigPicture);
    m_libraryView->setFocus();
    if (!gameId.isEmpty()) {
        m_selectedGameId = gameId;
        m_libraryView->setSelectedGame(gameId);
        refreshSelectionBar();
    }
}

void MainWindow::refreshBigPicture()
{
    if (!m_bigPicture->isVisible())
        return;
    QList<Game> all = m_library.games();
    sortGames(all);
    BigPictureView::Tab everything{QStringLiteral("all"), Vanta::tr("All games"), all};
    BigPictureView::Tab favorites{QStringLiteral("favorites"), Vanta::tr("Favorites"), {}};
    BigPictureView::Tab recent{QStringLiteral("recent"), Vanta::tr("Recently played"), {}};
    for (const Game &game : all) {
        if (game.favorite)
            favorites.games.append(game);
        if (game.lastPlayed.isValid())
            recent.games.append(game);
    }
    std::stable_sort(recent.games.begin(), recent.games.end(), [](const Game &left, const Game &right) {
        return left.lastPlayed > right.lastPlayed;
    });
    QList<BigPictureView::Tab> tabs = {everything, favorites, recent};
    for (const QString &category : categoriesInUse(all)) {
        BigPictureView::Tab tab{QStringLiteral("category.") + category, category, {}};
        for (const Game &game : all) {
            if (game.categories.contains(category, Qt::CaseInsensitive))
                tab.games.append(game);
        }
        tabs.append(tab);
    }
    m_bigPicture->setTabs(tabs);
    m_bigPicture->setRunningGames(m_launcher.runningGameIds());
}

void MainWindow::activateFromBigPicture(const QString &gameId)
{
    if (!m_launcher.isRunning(gameId)) {
        requestLaunch(gameId);
        return;
    }
    const auto reply = QMessageBox::question(
        this, Vanta::tr("Stop game"), Vanta::tr("Stop %1? Unsaved progress is lost.").arg(m_library.gameById(gameId).name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (reply == QMessageBox::Yes)
        requestStop(gameId);
}

void MainWindow::handleGamepad(GamepadAction action)
{
    // Without a focused window the controller belongs to the game.
    if (!m_bigPicture->isVisible() || !QApplication::activeWindow())
        return;
    QWidget *dialog = QApplication::activeModalWidget();
    if (!dialog) {
        m_bigPicture->handleAction(action);
        return;
    }
    int key = 0;
    switch (action) {
    case GamepadAction::Left:
    case GamepadAction::Up: key = Qt::Key_Backtab; break;
    case GamepadAction::Right:
    case GamepadAction::Down: key = Qt::Key_Tab; break;
    case GamepadAction::Accept: key = Qt::Key_Space; break;
    case GamepadAction::Back: key = Qt::Key_Escape; break;
    default: return;
    }
    QWidget *target = dialog->focusWidget() ? dialog->focusWidget() : dialog;
    const Qt::KeyboardModifiers modifiers = key == Qt::Key_Backtab ? Qt::ShiftModifier : Qt::NoModifier;
    QApplication::postEvent(target, new QKeyEvent(QEvent::KeyPress, key, modifiers));
    QApplication::postEvent(target, new QKeyEvent(QEvent::KeyRelease, key, modifiers));
}

void MainWindow::refreshLibrary()
{
    if (!m_refreshTimer) {
        m_refreshTimer = new QTimer(this);
        m_refreshTimer->setSingleShot(true);
        m_refreshTimer->setInterval(40);
        connect(m_refreshTimer, &QTimer::timeout, this, &MainWindow::refreshLibraryImmediately);
    }
    if (!m_refreshTimer->isActive())
        m_refreshTimer->start();
}

void MainWindow::refreshLibraryImmediately()
{
    if (m_refreshTimer && m_refreshTimer->isActive())
        m_refreshTimer->stop();
    refreshSidebar();
    applyFilter();
    refreshStatus();
    refreshBigPicture();
}

void MainWindow::refreshSidebar()
{
    if (!m_sidebar)
        return;
    m_sidebar->setGames(m_library.games());
    // The row disappears with its last game. Keeping the filter would show an
    // empty list under a sidebar that highlights All games.
    if (m_sidebar->targetFor(m_filterId) == nullptr)
        m_filterId = QStringLiteral("library.games");
    m_sidebar->setCurrentItem(m_filterId);
}

// Keeps the bottom detail strip in sync with the current selection.
void MainWindow::refreshSelectionBar()
{
    if (!m_selectionBar)
        return;
    if (m_selectedGameId.isEmpty()) {
        m_selectionBar->setGame(Game());
        return;
    }
    bool found = false;
    const Game game = m_library.gameById(m_selectedGameId, &found);
    m_selectionBar->setGame(found ? game : Game());
    m_selectionBar->setRunning(found && m_launcher.isRunning(game.id));
}

void MainWindow::refreshStatus()
{
    if (!m_statusLabel)
        return;
    const int scanning = m_scanner.activeScanCount();
    if (scanning > 0) {
        m_statusLabel->setText(Vanta::tr("Scanning %n game(s)…", nullptr, scanning));
    } else if (!m_statusMessage.isEmpty()) {
        m_statusLabel->setText(m_statusMessage);
    } else {
        m_statusLabel->clear();
    }
    if (!m_runningLabel)
        return;
    const int running = m_running.size();
    m_runningLabel->setText(running == 0 ? QString()
                                         : Vanta::tr("%1 running").arg(running));
    m_statusLabel->parentWidget()->setVisible(scanning > 0 || !m_statusMessage.isEmpty() || running > 0);
}

void MainWindow::setStatusMessage(const QString &message, int timeoutMs)
{
    if (!m_statusLabel)
        return;
    m_statusMessage = message;
    m_bigPicture->setMessage(message);
    refreshStatus();
    const int serial = ++m_statusMessageSerial;
    QTimer::singleShot(timeoutMs, this, [this, serial] {
        if (serial != m_statusMessageSerial)
            return;
        m_statusMessage.clear();
        m_bigPicture->setMessage(QString());
        refreshStatus();
    });
}

void MainWindow::warn(const QString &message)
{
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("Vanta"));
    box.setText(message);
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

void MainWindow::refreshIcons()
{
    const ThemeColors &colors = m_theme.colors();
    Icons::setButtonIcon(m_addButton, Glyph::Plus, QColor(Qt::white), 16);
    Icons::setButtonIcon(m_addMenuButton, Glyph::ChevronDown, QColor(Qt::white), 13);
    Icons::setButtonIcon(m_filterButton, Glyph::Filter, colors.muted, 17);
    Icons::setButtonIcon(m_mainMenuButton, Glyph::More, colors.text, 17);
    Icons::setButtonIcon(m_viewMenuButton, Glyph::ChevronDown, colors.muted, 13);
    Icons::setButtonIcon(m_viewOptionsButton,
                         m_library.settings().viewMode == ViewMode::Grid ? Glyph::List : Glyph::Grid,
                         colors.text, 17);
    if (QWidget *searchIcon = m_searchContainer->findChild<QLabel *>(QStringLiteral("searchIcon")))
        static_cast<QLabel *>(searchIcon)->setPixmap(Icons::icon(Glyph::Search, colors.muted, 16).pixmap(16, 16));
    Icons::setButtonIcon(m_searchClearButton, Glyph::Close, colors.muted, 13);
    m_searchClearButton->setVisible(!m_searchText.isEmpty());
    if (m_selectionBar)
        m_selectionBar->refreshTheme();

    m_addMenu->clear();
    auto *quickAddItem = m_addMenu->addAction(Vanta::tr("Quick add…") + QStringLiteral("\tCtrl+Shift+N"));
    connect(quickAddItem, &QAction::triggered, this, &MainWindow::openQuickAdd);
    auto *addItem = m_addMenu->addAction(Vanta::tr("Add game…") + QStringLiteral("\tCtrl+N"));
    connect(addItem, &QAction::triggered, this, &MainWindow::openAddDialog);
    m_addMenu->addSeparator();
    auto *importItem = m_addMenu->addAction(Vanta::tr("Port external libraries…"));
    connect(importItem, &QAction::triggered, this, &MainWindow::openLibraryImportDialog);

    m_viewMenu->clear();
    auto *gridAction = m_viewMenu->addAction(Vanta::tr("Grid view"));
    gridAction->setCheckable(true);
    gridAction->setChecked(m_library.settings().viewMode == ViewMode::Grid);
    connect(gridAction, &QAction::triggered, this, [this] {
        AppSettings settings = m_library.settings();
        settings.viewMode = ViewMode::Grid;
        m_library.updateSettings(settings);
        m_libraryView->setViewMode(ViewMode::Grid);
        refreshIcons();
    });
    auto *listAction = m_viewMenu->addAction(Vanta::tr("List view"));
    listAction->setCheckable(true);
    listAction->setChecked(m_library.settings().viewMode == ViewMode::List);
    connect(listAction, &QAction::triggered, this, [this] {
        AppSettings settings = m_library.settings();
        settings.viewMode = ViewMode::List;
        m_library.updateSettings(settings);
        m_libraryView->setViewMode(ViewMode::List);
        refreshIcons();
    });
    m_viewMenu->addSeparator();
    auto *badges = m_viewMenu->addAction(Vanta::tr("Show badges"));
    badges->setCheckable(true);
    badges->setChecked(m_library.settings().showBadges);
    connect(badges, &QAction::triggered, this, [this](bool checked) {
        AppSettings settings = m_library.settings();
        settings.showBadges = checked;
        m_library.updateSettings(settings);
    });
    auto *animations = m_viewMenu->addAction(Vanta::tr("Subtle animations"));
    animations->setCheckable(true);
    animations->setChecked(m_library.settings().animations);
    connect(animations, &QAction::triggered, this, [this](bool checked) {
        AppSettings settings = m_library.settings();
        settings.animations = checked;
        m_library.updateSettings(settings);
        m_theme.setAnimationsEnabled(checked);
    });
    m_viewMenu->addSeparator();
    auto *sizes = m_viewMenu->addMenu(Vanta::tr("Cover size"));
    for (CoverSize size : {CoverSize::Small, CoverSize::Medium, CoverSize::Large}) {
        auto *action = sizes->addAction(coverSizeDisplayName(size));
        action->setCheckable(true);
        action->setChecked(m_library.settings().coverSize == size);
        connect(action, &QAction::triggered, this, [this, size] {
            AppSettings settings = m_library.settings();
            settings.coverSize = size;
            m_library.updateSettings(settings);
            refreshIcons();
        });
    }

    m_mainMenu->clear();
    auto *addAction = m_mainMenu->addAction(Vanta::tr("Add game…"));
    connect(addAction, &QAction::triggered, this, &MainWindow::openAddDialog);
    auto *quickAddAction = m_mainMenu->addAction(Vanta::tr("Quick add…"));
    connect(quickAddAction, &QAction::triggered, this, &MainWindow::openQuickAdd);
    auto *scanAction = m_mainMenu->addAction(Vanta::tr("Scan library"));
    connect(scanAction, &QAction::triggered, this, [this] { scanLibrary(false); });
    auto *rescanAction = m_mainMenu->addAction(Vanta::tr("Rescan all games"));
    connect(rescanAction, &QAction::triggered, this, [this] { scanLibrary(true); });
    auto *coversAction = m_mainMenu->addAction(Vanta::tr("Fetch missing covers"));
    connect(coversAction, &QAction::triggered, this, &MainWindow::fetchMissingCovers);
    auto *logsAction = m_mainMenu->addAction(Vanta::tr("Logs…"));
    connect(logsAction, &QAction::triggered, this, &MainWindow::openLogsForSelection);
    m_mainMenu->addSeparator();
    auto *runnersAction = m_mainMenu->addAction(Vanta::tr("Download runners…"));
    connect(runnersAction, &QAction::triggered, this, &MainWindow::openRunnerInstallDialog);
    auto *portAction = m_mainMenu->addAction(Vanta::tr("Port external libraries…"));
    connect(portAction, &QAction::triggered, this, &MainWindow::openLibraryImportDialog);
    auto *bigPictureAction = m_mainMenu->addAction(Vanta::tr("Big picture") + QStringLiteral("\tF11"));
    connect(bigPictureAction, &QAction::triggered, this, &MainWindow::enterBigPicture);
    auto *backupAction = m_mainMenu->addAction(Vanta::tr("Back up library…"));
    connect(backupAction, &QAction::triggered, this, &MainWindow::backUpLibrary);
    auto *restoreAction = m_mainMenu->addAction(Vanta::tr("Restore library…"));
    connect(restoreAction, &QAction::triggered, this, &MainWindow::restoreLibrary);
    auto *settingsAction = m_mainMenu->addAction(Vanta::tr("Settings…"));
    connect(settingsAction, &QAction::triggered, this, &MainWindow::openSettingsDialog);
    auto *tutorialAction = m_mainMenu->addAction(Vanta::tr("Show tutorial"));
    connect(tutorialAction, &QAction::triggered, this, [this] { showTutorial(0); });
    m_mainMenu->addSeparator();
    auto *updateAction = m_mainMenu->addAction(Vanta::tr("Check for updates…"));
    connect(updateAction, &QAction::triggered, this, [this] { checkForUpdates(true); });
    auto *aboutAction = m_mainMenu->addAction(Vanta::tr("About Vanta"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::openAboutDialog);
    auto *quitAction = m_mainMenu->addAction(Vanta::tr("Quit"));
    quitAction->setShortcut(QKeySequence::Quit);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    buildFilterMenu();
}

void MainWindow::buildFilterMenu()
{
    if (!m_filterMenu)
        return;
    m_filterMenu->clear();

    auto *compatMenu = m_filterMenu->addMenu(Vanta::tr("Compatibility"));
    const QList<QPair<CompatibilityFilter, QString>> compatOptions = {
        {CompatibilityFilter::All, compatibilityFilterDisplayName(CompatibilityFilter::All)},
        {CompatibilityFilter::Detected, compatibilityFilterDisplayName(CompatibilityFilter::Detected)},
        {CompatibilityFilter::NeedsAttention, compatibilityFilterDisplayName(CompatibilityFilter::NeedsAttention)},
        {CompatibilityFilter::NotDetected, compatibilityFilterDisplayName(CompatibilityFilter::NotDetected)}
    };
    for (const auto &option : compatOptions) {
        auto *action = compatMenu->addAction(option.second);
        action->setCheckable(true);
        action->setChecked(m_compatibilityFilter == option.first);
        connect(action, &QAction::triggered, this, [this, filter = option.first] {
            m_compatibilityFilter = filter;
            buildFilterMenu();
            applyFilter();
        });
    }

    auto *installMenu = m_filterMenu->addMenu(Vanta::tr("Installation"));
    const QList<QPair<InstallFilter, QString>> installOptions = {
        {InstallFilter::All, installFilterDisplayName(InstallFilter::All)},
        {InstallFilter::Installed, installFilterDisplayName(InstallFilter::Installed)},
        {InstallFilter::Missing, installFilterDisplayName(InstallFilter::Missing)}
    };
    for (const auto &option : installOptions) {
        auto *action = installMenu->addAction(option.second);
        action->setCheckable(true);
        action->setChecked(m_installFilter == option.first);
        connect(action, &QAction::triggered, this, [this, filter = option.first] {
            m_installFilter = filter;
            buildFilterMenu();
            applyFilter();
        });
    }

    auto *favorites = m_filterMenu->addAction(Vanta::tr("Favorites only"));
    favorites->setCheckable(true);
    favorites->setChecked(m_favoritesOnly);
    connect(favorites, &QAction::triggered, this, [this](bool checked) {
        m_favoritesOnly = checked;
        buildFilterMenu();
        applyFilter();
    });

    // The hide list is the part that persists: the same games a player never
    // wants to see stay hidden across restarts.
    auto *hideMenu = m_filterMenu->addMenu(Vanta::tr("Hide"));

    auto *hideAttention = hideMenu->addAction(Vanta::tr("Games that need attention"));
    hideAttention->setCheckable(true);
    hideAttention->setChecked(m_hideNeedsAttention);
    connect(hideAttention, &QAction::triggered, this, [this](bool checked) {
        m_hideNeedsAttention = checked;
        buildFilterMenu();
        persistFilterList();
        applyFilter();
    });

    hideMenu->addSeparator();
    const QList<RunnerType> runners = {
        RunnerType::Native, RunnerType::Wine, RunnerType::Proton, RunnerType::Flatpak, RunnerType::Custom
    };
    for (RunnerType runner : runners) {
        // The action text is translated, but the hide list is keyed by the
        // stable English runner token so a saved filter survives a language change.
        const QString token = runnerName(runner);
        auto *action = hideMenu->addAction(Vanta::tr("%1 games").arg(runnerDisplayName(runner)));
        action->setCheckable(true);
        action->setChecked(m_hiddenRunners.contains(token));
        connect(action, &QAction::triggered, this, [this, token](bool checked) {
            if (checked) {
                if (!m_hiddenRunners.contains(token))
                    m_hiddenRunners.append(token);
            } else {
                m_hiddenRunners.removeAll(token);
            }
            buildFilterMenu();
            persistFilterList();
            applyFilter();
        });
    }

    m_filterMenu->addSeparator();
    auto *clear = m_filterMenu->addAction(Vanta::tr("Clear filters"));
    connect(clear, &QAction::triggered, this, [this] {
        m_compatibilityFilter = CompatibilityFilter::All;
        m_installFilter = InstallFilter::All;
        m_favoritesOnly = false;
        m_hideNeedsAttention = false;
        m_hiddenRunners.clear();
        buildFilterMenu();
        persistFilterList();
        applyFilter();
    });
    const bool active = m_compatibilityFilter != CompatibilityFilter::All
        || m_installFilter != InstallFilter::All || m_favoritesOnly
        || m_hideNeedsAttention || !m_hiddenRunners.isEmpty();
    m_filterButton->setProperty("active", active);
    const QString filterLabel = active ? Vanta::tr("Filters are active") : Vanta::tr("Filters");
    m_filterButton->setToolTip(filterLabel);
    m_filterButton->setAccessibleName(filterLabel);
    m_filterButton->style()->unpolish(m_filterButton);
    m_filterButton->style()->polish(m_filterButton);
}

void MainWindow::persistFilterList()
{
    AppSettings settings = m_library.settings();
    if (settings.hideNeedsAttention == m_hideNeedsAttention
        && settings.hiddenRunners == m_hiddenRunners) {
        return;
    }
    settings.hideNeedsAttention = m_hideNeedsAttention;
    settings.hiddenRunners = m_hiddenRunners;
    m_library.updateSettings(settings);
}

void MainWindow::selectFilter(const QString &id)
{
    m_filterId = id;
    m_sidebar->setCurrentItem(id);
    updateFilterLabel();
    applyFilter();
    AppSettings settings = m_library.settings();
    if (settings.rememberSidebarSelection && settings.lastSidebarItem != id) {
        settings.lastSidebarItem = id;
        m_library.updateSettings(settings);
    }
}

void MainWindow::updateFilterLabel()
{
    const QString label = m_sidebar->labelFor(m_filterId);
    m_titleLabel->setText(label);
}

bool MainWindow::matchesSearch(const Game &game) const
{
    if (m_searchText.trimmed().isEmpty())
        return true;
    const QString needle = m_searchText.trimmed();
    return game.name.contains(needle, Qt::CaseInsensitive)
        || game.source.contains(needle, Qt::CaseInsensitive)
        || game.gameDirectory.contains(needle, Qt::CaseInsensitive)
        || game.executable.contains(needle, Qt::CaseInsensitive)
        || !game.categories.filter(needle, Qt::CaseInsensitive).isEmpty()
        || runnerDisplayName(game.runner).contains(needle, Qt::CaseInsensitive);
}

bool MainWindow::matchesFilter(const Game &game) const
{
    if (!matchesSearch(game))
        return false;
    if (m_favoritesOnly && !game.favorite)
        return false;

    // The persisted hide list trims clutter from the broad views, but a view
    // that explicitly asks for a runner or for the attention state still shows
    // it, otherwise its sidebar entry would always come up empty.
    if (m_hideNeedsAttention && m_filterId != QStringLiteral("compat.attention")
        && scanNeedsAttention(game.compatibility))
        return false;
    if (!m_hiddenRunners.isEmpty()) {
        const QString name = runnerName(game.runner);
        if (m_hiddenRunners.contains(name) && m_filterId != QStringLiteral("runner.") + name)
            return false;
    }

    switch (m_compatibilityFilter) {
    case CompatibilityFilter::All:
        break;
    case CompatibilityFilter::Detected:
        if (!scanIsDetected(game.compatibility))
            return false;
        break;
    case CompatibilityFilter::NeedsAttention:
        if (!scanNeedsAttention(game.compatibility))
            return false;
        break;
    case CompatibilityFilter::NotDetected:
        if (game.compatibility != ScanState::NotScanned
            && game.compatibility != ScanState::NoKnownComponents)
            return false;
        break;
    }

    switch (m_installFilter) {
    case InstallFilter::All:
        break;
    case InstallFilter::Installed:
        if (!game.executableExists())
            return false;
        break;
    case InstallFilter::Missing:
        if (game.executableExists())
            return false;
        break;
    }

    if (m_filterId == QStringLiteral("library.games"))
        return true;
    if (m_filterId == QStringLiteral("library.favorites"))
        return game.favorite;
    if (m_filterId == QStringLiteral("library.recent")) {
        if (!game.lastPlayed.isValid())
            return false;
        return game.lastPlayed >= QDateTime::currentDateTime().addDays(-30);
    }
    if (m_filterId.startsWith(QStringLiteral("category.")))
        return game.categories.contains(m_filterId.mid(9), Qt::CaseInsensitive);
    if (m_filterId.startsWith(QStringLiteral("source.")))
        // The sidebar counts a game without a source as Manual.
        return (game.source.isEmpty() ? QStringLiteral("Manual") : game.source)
                   .compare(m_filterId.mid(7), Qt::CaseInsensitive) == 0;
    if (m_filterId.startsWith(QStringLiteral("runner.")))
        return runnerName(game.runner) == m_filterId.mid(7);
    if (m_filterId.startsWith(QStringLiteral("platform.")))
        return platformName(game.platform) == m_filterId.mid(9);
    if (m_filterId == QStringLiteral("compat.detected"))
        return scanIsDetected(game.compatibility);
    if (m_filterId == QStringLiteral("compat.attention"))
        return scanNeedsAttention(game.compatibility);
    if (m_filterId == QStringLiteral("compat.notdetected"))
        return game.compatibility == ScanState::NotScanned
            || game.compatibility == ScanState::NoKnownComponents;
    return true;
}

void MainWindow::sortGames(QList<Game> &games) const
{
    const AppSettings &settings = m_library.settings();
    const bool ascending = settings.ascending;
    const SortMode mode = settings.sortMode;
    // Only the chosen key follows the direction. Ties fall back to the name and
    // then the id, so equal games keep one order across refreshes instead of
    // swapping places.
    std::sort(games.begin(), games.end(), [mode, ascending](const Game &left, const Game &right) {
        if (mode == SortMode::LastPlayed && left.lastPlayed != right.lastPlayed)
            return (left.lastPlayed < right.lastPlayed) == ascending;
        if (mode == SortMode::Playtime && left.playtimeSeconds != right.playtimeSeconds)
            return (left.playtimeSeconds < right.playtimeSeconds) == ascending;
        const int byName = QString::localeAwareCompare(left.name, right.name);
        if (byName != 0)
            return (byName < 0) == (ascending || mode != SortMode::Name);
        return left.id < right.id;
    });
}

QList<Game> MainWindow::filteredGames() const
{
    QList<Game> games;
    for (const Game &game : m_library.games()) {
        if (matchesFilter(game))
            games.append(game);
    }
    sortGames(games);
    return games;
}

void MainWindow::applyFilter()
{
    const QList<Game> games = filteredGames();
    if (!m_selectedGameId.isEmpty() &&
        std::none_of(games.cbegin(), games.cend(), [this](const Game &game) {
            return game.id == m_selectedGameId;
        })) {
        m_selectedGameId.clear();
    }
    m_libraryView->setSelectedGame(m_selectedGameId);
    m_libraryView->setGames(games);
    updateFilterLabel();

    const int total = m_library.games().size();
    if (total == 0) {
        m_libraryView->showEmptyState(
            Vanta::tr("No games yet"),
            Vanta::tr("Add a game from a folder or executable on this computer."),
            true);
    } else if (games.isEmpty()) {
        m_libraryView->showEmptyState(
            Vanta::tr("No games match your filters"),
            Vanta::tr("Try another search or clear the filters."),
            false);
    }

    m_subtitleLabel->setVisible(total > 0);
    m_subtitleLabel->setText(games.size() == total
        ? Vanta::tr("%L1 total").arg(total)
        : Vanta::tr("Showing %L1 of %L2").arg(games.size()).arg(total));
    refreshSelectionBar();
}

void MainWindow::scheduleAutoScan()
{
    if (!m_library.settings().automaticScanning || m_scannedOnce || m_library.games().isEmpty())
        return;
    m_scannedOnce = true;
    QTimer::singleShot(150, this, [this] { scanLibrary(false); });
}

void MainWindow::scanGame(const QString &gameId, bool force)
{
    const bool found = m_library.hasGame(gameId);
    if (!found) {
        setStatusMessage(Vanta::tr("The selected game is no longer in the library."));
        return;
    }
    m_scanner.scanGame(gameId, force);
    refreshStatus();
}

void MainWindow::scanLibrary(bool force)
{
    if (m_library.games().isEmpty()) {
        setStatusMessage(Vanta::tr("Add a game before scanning."));
        return;
    }
    m_scanner.scanLibrary(force);
    refreshStatus();
}

void MainWindow::openAddDialog()
{
    AddEditDialog dialog(Game::create(), true, m_library.settings(),
                         categoriesInUse(m_library.games()), &m_theme, this);
    connect(&dialog, &AddEditDialog::profilesChanged, this, &MainWindow::storeProfiles);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Game game = dialog.resultGame();
    game.modifiedAt = QDateTime::currentDateTime();
    if (!m_library.addGame(game)) {
        warn(Vanta::tr("The game could not be added. Check that the name and paths are valid."));
        return;
    }
    m_selectedGameId = game.id;
    m_libraryView->setSelectedGame(game.id);
    setStatusMessage(Vanta::tr("Added %1.").arg(game.name));
    prepareAddedGames({game});
}

void MainWindow::prepareAddedGames(const QList<Game> &games)
{
    for (const Game &game : games) {
        if (m_library.settings().automaticScanning)
            scanGame(game.id, false);
        if (m_library.settings().fetchCoversAutomatically && game.coverPath.trimmed().isEmpty())
            fetchCoverForGame(game.id, game.name);
    }
}

void MainWindow::openQuickAdd()
{
    const QString start = m_quickAddDirectory.isEmpty() ? QDir::homePath() : m_quickAddDirectory;
    const QStringList files = QFileDialog::getOpenFileNames(
        this, Vanta::tr("Choose one or more game executables"), start,
        Vanta::tr("Windows executables (*.exe);;All files (*)"));
    if (files.isEmpty())
        return;
    m_quickAddDirectory = QFileInfo(files.first()).absolutePath();
    quickAddFiles(files);
}

void MainWindow::quickAddFiles(const QStringList &files)
{
    QList<Game> added;
    QStringList known;
    QString knownId;
    QStringList problems;
    QStringList notes;
    for (const QString &file : files) {
        // Checked against this batch too: two links can lead to one file.
        QString existing = QuickAdd::existingGameId(m_library.games(), file);
        if (existing.isEmpty() && !QuickAdd::existingGameId(added, file).isEmpty())
            continue;
        if (!existing.isEmpty()) {
            knownId = existing;
            known.append(m_library.gameById(existing).name);
            continue;
        }
        const QuickAddResult result = QuickAdd::build(file, m_library.settings());
        if (!result.ok()) {
            if (!problems.contains(result.error))
                problems.append(result.error);
            continue;
        }
        for (const QString &note : result.notes) {
            if (!notes.contains(note))
                notes.append(note);
        }
        added.append(result.game);
    }

    if (!added.isEmpty() && m_library.addGames(added) == 0) {
        // The library already reported why it could not be written.
        return;
    }

    if (!added.isEmpty() || !knownId.isEmpty()) {
        m_selectedGameId = added.isEmpty() ? knownId : added.last().id;
        m_libraryView->setSelectedGame(m_selectedGameId);
        refreshSelectionBar();
    }

    QStringList message;
    if (added.size() == 1) {
        const Game &game = added.first();
        const QString runner = game.runner == RunnerType::Proton
            ? QFileInfo(RunnerDetector::protonBaseDirectory(game.runnerPath)).fileName()
            : runnerDisplayName(game.runner);
        message.append(Vanta::tr("Added %1 with %2. Right-click it to edit.").arg(game.name, runner));
    } else if (added.size() > 1) {
        message.append(Vanta::tr("Added %n game(s).", nullptr, static_cast<int>(added.size())));
    }
    if (!known.isEmpty())
        message.append(Vanta::tr("Already in the library: %1.").arg(known.join(QStringLiteral(", "))));
    message.append(notes);
    if (!message.isEmpty())
        setStatusMessage(message.join(QLatin1Char(' ')), 12000);

    prepareAddedGames(added);
    if (!problems.isEmpty())
        warn(problems.join(QStringLiteral("\n\n")));
}

void MainWindow::openFromAnotherStart(const StartRequest &request)
{
    if (isMinimized())
        setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    // Wayland only lets a window take focus with a token from the application
    // the user acted in. Qt reads it from the environment, where it must not
    // stay: a game started later would inherit it.
    if (!request.activationToken.isEmpty())
        qputenv("XDG_ACTIVATION_TOKEN", request.activationToken.toUtf8());
    activateWindow();
    qunsetenv("XDG_ACTIVATION_TOKEN");
    handleStartRequest(request);
}

void MainWindow::handleStartRequest(const StartRequest &request)
{
    if (request.bigPicture)
        enterBigPicture();
    if (!request.files.isEmpty())
        quickAddFiles(request.files);
    if (request.launchGameId.isEmpty())
        return;
    if (!m_library.hasGame(request.launchGameId)) {
        warn(Vanta::tr("The game this shortcut starts is no longer in the library."));
        return;
    }
    // An open dialog may be a question about another launch, and answering it
    // later would act on the wrong game.
    if (QApplication::activeModalWidget()) {
        setStatusMessage(Vanta::tr("Close the open dialog, then use the shortcut again."), 12000);
        return;
    }
    m_selectedGameId = request.launchGameId;
    m_libraryView->setSelectedGame(m_selectedGameId);
    refreshSelectionBar();
    requestLaunch(request.launchGameId);
}

namespace {
QStringList droppedFiles(const QMimeData *data)
{
    QStringList files;
    for (const QUrl &url : data->urls()) {
        if (url.isLocalFile())
            files.append(url.toLocalFile());
    }
    return files;
}
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (droppedFiles(event->mimeData()).isEmpty())
        return;
    // Copy, whatever the source prefers: a file manager would delete the
    // original after a move.
    event->setDropAction(Qt::CopyAction);
    event->accept();
    m_dropOverlay->setGeometry(centralWidget()->rect());
    m_dropOverlay->raise();
    m_dropOverlay->show();
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent *event)
{
    m_dropOverlay->hide();
    QMainWindow::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    m_dropOverlay->hide();
    const QStringList files = droppedFiles(event->mimeData());
    if (files.isEmpty())
        return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
    // Adding can open a message box, and the application the files came from
    // stays blocked until this handler returns.
    QTimer::singleShot(0, this, [this, files] { quickAddFiles(files); });
}

void MainWindow::createShortcut(const QString &gameId, DesktopShortcut::Location location)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    QString error;
    if (DesktopShortcut::create(game, location, &error).isEmpty()) {
        warn(error);
        return;
    }
    setStatusMessage(location == DesktopShortcut::Location::Desktop
                         ? Vanta::tr("Added a shortcut for %1 to the desktop.").arg(game.name)
                         : Vanta::tr("Added %1 to the application menu.").arg(game.name));
}

void MainWindow::fetchCoverForGame(const QString &gameId, const QString &gameName)
{
    if (!m_coverFetcher)
        return;
    m_coverFetcher->setApiKey(m_library.settings().steamGridDbApiKey);
    m_coverFetcher->fetchCover(gameId, gameName);
}

// Opens the artwork picker so the user can see every available cover instead of
// silently accepting the first grid SteamGridDB returns.
void MainWindow::chooseCoverArt(const QString &gameId)
{
    if (!m_coverFetcher)
        return;
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    if (!m_coverFetcher->hasApiKey()) {
        warn(Vanta::tr("Add a SteamGridDB API key in Settings → Covers first."));
        return;
    }

    m_pendingPickGameId = gameId;
    m_pendingPickName = game.name;
    m_coverFetcher->setApiKey(m_library.settings().steamGridDbApiKey);
    setStatusMessage(Vanta::tr("Looking for cover art for “%1”…").arg(game.name));
    m_coverFetcher->listCoverArt(gameId, game.name);
}

void MainWindow::openEditDialog(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    AddEditDialog dialog(game, false, m_library.settings(), categoriesInUse(m_library.games()), &m_theme, this);
    connect(&dialog, &AddEditDialog::profilesChanged, this, &MainWindow::storeProfiles);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Game updated = dialog.resultGame();
    updated.modifiedAt = QDateTime::currentDateTime();
    if (!m_library.updateGame(updated)) {
        warn(Vanta::tr("The game could not be saved."));
        return;
    }
    m_scanner.invalidate(gameId);
    setStatusMessage(Vanta::tr("Saved %1.").arg(updated.name));
    if (m_library.settings().automaticScanning)
        scanGame(gameId, false);
}

void MainWindow::storeProfiles(const QList<ConfigProfile> &profiles)
{
    AppSettings settings = m_library.settings();
    settings.profiles = profiles;
    m_library.updateSettings(settings);
}

void MainWindow::applyProfile(const QString &gameId, const QString &profileName)
{
    bool found = false;
    Game game = m_library.gameById(gameId, &found);
    const ConfigProfile *profile = m_library.settings().profile(profileName);
    if (!found || !profile)
        return;
    QString error;
    QStringList notes;
    if (!QuickAdd::applyProfile(game, *profile, m_library.settings(), &error, &notes)) {
        warn(error);
        return;
    }
    if (!m_library.updateGame(game))
        return;
    notes.prepend(Vanta::tr("Applied the profile “%1” to %2.").arg(profileName, game.name));
    setStatusMessage(notes.join(QLatin1Char(' ')), 9000);
}

void MainWindow::openDetailsDialog(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;

    GameDetailsDialog dialog(game, m_scanner.resultFor(gameId), m_launcher.isRunning(gameId), &m_theme, this);
    dialog.setLogsAvailable(runnerIsWineLike(game.runner) || !LaunchLogs::list(gameId, 1).isEmpty());
    const int result = dialog.exec();
    if (result != QDialog::Accepted)
        return;
    switch (dialog.requestedAction()) {
    case GameDetailsDialog::Action::Launch:
        requestLaunch(gameId);
        break;
    case GameDetailsDialog::Action::Stop:
        requestStop(gameId);
        break;
    case GameDetailsDialog::Action::Edit:
        openEditDialog(gameId);
        break;
    case GameDetailsDialog::Action::OnlineFix:
        openOnlineFixDialog(gameId);
        break;
    case GameDetailsDialog::Action::Mods:
        openModManager(gameId);
        break;
    case GameDetailsDialog::Action::Logs:
        openLogs(gameId);
        break;
    case GameDetailsDialog::Action::Scan:
        scanGame(gameId, true);
        break;
    case GameDetailsDialog::Action::OpenFolder:
        openGameFolder(gameId);
        break;
    case GameDetailsDialog::Action::OpenPrefix:
        openGamePrefix(gameId);
        break;
    case GameDetailsDialog::Action::None:
        break;
    }
}

void MainWindow::openOnlineFixDialog(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    const OnlineFixInfo info = onlineFixInfoFor(game);
    OnlineFixDialog dialog(game, info, OnlineFixDialog::Mode::Manage, &m_theme, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Game updated = dialog.resultGame();
    updated.modifiedAt = QDateTime::currentDateTime();
    if (!m_library.updateGame(updated)) {
        warn(Vanta::tr("The OnlineFix policy could not be saved."));
        return;
    }
    setStatusMessage(Vanta::tr("Updated the OnlineFix policy for %1.").arg(updated.name));
}

void MainWindow::openModManager(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;

    ModManagerDialog dialog(game, &m_theme, this);
    connect(&dialog, &ModManagerDialog::modsChanged, this, [this, gameId] {
        bool exists = false;
        Game updated = m_library.gameById(gameId, &exists);
        if (!exists)
            return;
        if (!updated.bepinexCompatibility) {
            updated.bepinexCompatibility = true;
            updated.modifiedAt = QDateTime::currentDateTime();
            m_library.updateGame(updated);
        }
        m_scanner.invalidate(gameId);
        if (m_library.settings().automaticScanning)
            scanGame(gameId, false);
    });
    connect(&dialog, &ModManagerDialog::communityResolved, this,
            [this, gameId](const QString &community) {
                bool exists = false;
                Game updated = m_library.gameById(gameId, &exists);
                if (!exists || community.trimmed().isEmpty()
                    || updated.thunderstoreCommunity == community) {
                    return;
                }
                updated.thunderstoreCommunity = community;
                updated.modifiedAt = QDateTime::currentDateTime();
                m_library.updateGame(updated);
            });
    dialog.exec();
}

void MainWindow::openLogs(const QString &gameId, const QString &path)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;

    LogsDialog dialog(game.id, game.name, &m_theme, this);
    if (!path.isEmpty())
        dialog.selectLog(path);
    dialog.exec();
}

void MainWindow::openLogsForSelection()
{
    if (!m_selectedGameId.isEmpty()) {
        openLogs(m_selectedGameId);
        return;
    }

    // No card is selected, so fall back to the game with the newest log
    // instead of making the user hunt for one first.
    QString fallbackId;
    QDateTime newest;
    for (const Game &game : m_library.games()) {
        const QList<LaunchLogEntry> entries = LaunchLogs::list(game.id, 1);
        if (entries.isEmpty())
            continue;
        const QDateTime stamp = entries.first().finishedAt;
        if (fallbackId.isEmpty() || !newest.isValid() || stamp > newest) {
            fallbackId = game.id;
            newest = stamp;
        }
    }
    if (!fallbackId.isEmpty()) {
        openLogs(fallbackId);
        return;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(Vanta::tr("Logs"));
    box.setText(Vanta::tr("No launch log has been recorded yet. Start a game once and Vanta will keep the "
                               "runner output so you can inspect it here afterwards."));
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

void MainWindow::openSettingsDialog()
{
    const QString previousLanguage = m_library.settings().language;
    SettingsDialog dialog(m_library.settings(), &m_theme, &m_library, this);
    connect(&dialog, &SettingsDialog::runnersChanged, this, [this] { refreshStatus(); });
    connect(&dialog, &SettingsDialog::libraryChanged, this, [this] { refreshLibrary(); });
    connect(&dialog, &SettingsDialog::gamesImported, this, &MainWindow::handleGamesImported);
    if (dialog.exec() != QDialog::Accepted)
        return;

    AppSettings settings = dialog.resultSettings();
    storeWindowGeometry(settings);
    if (!m_library.updateSettings(settings)) {
        warn(Vanta::tr("Settings could not be saved."));
        // The dialog previewed the theme live, so the screen shows a choice that
        // was not persisted. Re-apply the stored one instead of leaving a theme
        // that vanishes at the next start.
        const AppSettings &stored = m_library.settings();
        m_theme.setChoice(stored.theme);
        m_theme.setAnimationsEnabled(stored.animations);
        m_theme.apply();
        return;
    }
    applyStoredSettings(previousLanguage);

    setStatusMessage(Vanta::tr("Settings saved."));
    if (dialog.replayTutorialRequested())
        showTutorial(0);
}

void MainWindow::applyStoredSettings(const QString &previousLanguage)
{
    const AppSettings settings = m_library.settings();
    m_theme.setChoice(settings.theme);
    m_theme.setAnimationsEnabled(settings.animations);
    m_theme.apply();
    m_libraryView->setViewMode(settings.viewMode);
    m_libraryView->setCoverSize(settings.coverSize);
    m_libraryView->setShowBadges(settings.showBadges);
    m_libraryView->setAnimationsEnabled(settings.animations);
    m_sidebar->setCollapsedGroups(settings.rememberCollapsedGroups ? settings.collapsedGroups : QJsonObject());
    refreshSidebar();
    applyFilter();
    refreshIcons();

    if (settings.language != previousLanguage) {
        I18n::install(settings.language);
        retranslateUi();
        // A scan result carries report text translated when the scan ran, so the
        // cached reports are in the language that was just left. Drop them and
        // rescan, exactly as the language check does on the next start.
        m_scanner.clearCache();
        scanLibrary(false);
    }
}

void MainWindow::backUpLibrary()
{
    const QString path = QFileDialog::getSaveFileName(
        this, Vanta::tr("Back up library"),
        QDir::home().filePath(LibraryBackup::suggestedFileName()), LibraryBackup::fileFilter());
    if (path.isEmpty())
        return;
    QString error;
    if (!LibraryBackup::write(path, m_library.games(), m_library.settings(), &error)) {
        warn(error);
        return;
    }
    setStatusMessage(Vanta::tr("Library backed up to %1.").arg(QDir::toNativeSeparators(path)), 12000);
}

void MainWindow::restoreLibrary()
{
    // A running game writes its playtime into the entry it was started from.
    if (!m_launcher.runningGameIds().isEmpty()) {
        warn(Vanta::tr("Close the running games before restoring a backup."));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, Vanta::tr("Restore library"), QDir::homePath(),
                                                      LibraryBackup::fileFilter());
    if (path.isEmpty())
        return;
    QString error;
    LibraryBackupContents contents;
    if (!LibraryBackup::read(path, &contents, &error)) {
        warn(error);
        return;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(Vanta::tr("Restore library"));
    box.setText(Vanta::tr("Replace your library with the %n game(s) in this backup?", nullptr,
                          static_cast<int>(contents.games.size())));
    box.setInformativeText(Vanta::tr("The backup is from %1. Your current library and settings are saved to a "
                                     "backup of their own first. Game files are not touched.")
                               .arg(formatLastPlayed(contents.createdAt)));
    box.setStandardButtons(QMessageBox::Cancel | QMessageBox::Yes);
    box.setDefaultButton(QMessageBox::Cancel);
    if (box.exec() != QMessageBox::Yes)
        return;

    const QString safetyCopy = LibraryBackup::safetyCopyPath(m_storage.configDirectory());
    if (!LibraryBackup::write(safetyCopy, m_library.games(), m_library.settings(), &error)) {
        warn(Vanta::tr("Nothing was restored, because the current library could not be saved first. %1").arg(error));
        return;
    }
    LibraryBackup::restoreCovers(contents);

    const AppSettings current = m_library.settings();
    AppSettings settings = contents.settings;
    // These describe this computer or its user, not the library.
    settings.steamGridDbApiKey = current.steamGridDbApiKey;
    settings.windowGeometry = current.windowGeometry;
    settings.windowMaximized = current.windowMaximized;
    settings.tutorialCompleted = current.tutorialCompleted;
    if (!m_library.replaceAll(contents.games, settings))
        return;

    m_selectedGameId.clear();
    m_filterId = QStringLiteral("library.games");
    m_hideNeedsAttention = settings.hideNeedsAttention;
    m_hiddenRunners = settings.hiddenRunners;
    m_scanner.clearCache();
    applyStoredSettings(current.language);
    if (settings.automaticScanning && settings.language == current.language && !contents.games.isEmpty())
        scanLibrary(false);
    setStatusMessage(Vanta::tr("Library restored. The previous one was saved to %1.")
                         .arg(QDir::toNativeSeparators(safetyCopy)), 20000);
}

void MainWindow::retranslateUi()
{
    // Header widgets whose text is written once at construction.
    if (m_searchField) {
        m_searchField->setPlaceholderText(Vanta::tr("Search your library…"));
        m_searchField->setAccessibleName(m_searchField->placeholderText());
    }
    if (m_searchClearButton)
        m_searchClearButton->setToolTip(Vanta::tr("Clear the search"));
    if (m_addButton) {
        m_addButton->setText(Vanta::tr("Add game"));
        m_addButton->setToolTip(Vanta::tr("Add game (Ctrl+N)"));
    }
    if (m_dropOverlay)
        m_dropOverlay->setText(Vanta::tr("Drop executables here to add them"));
    if (m_addMenuButton) {
        m_addMenuButton->setToolTip(Vanta::tr("Quick add and other ways to add games"));
        m_addMenuButton->setAccessibleName(m_addMenuButton->toolTip());
    }
    if (m_viewMenuButton)
        m_viewMenuButton->setToolTip(Vanta::tr("View options"));
    if (m_viewOptionsButton)
        m_viewOptionsButton->setToolTip(Vanta::tr("Change view"));
    if (m_mainMenuButton)
        m_mainMenuButton->setToolTip(Vanta::tr("More actions"));

    // The view and main menus are rebuilt from state inside refreshIcons(), and
    // it also refreshes the filter menu and the selection strip tooltips.
    refreshIcons();
    if (m_sidebar)
        m_sidebar->retranslate();
    if (m_libraryView)
        m_libraryView->retranslate();
    if (m_selectionBar)
        m_selectionBar->retranslate();
    if (m_updateBanner)
        m_updateBanner->retranslate();

    if (m_tutorial) {
        const bool active = m_tutorial->isVisible();
        const int step = m_tutorial->currentStep();
        showTutorialSteps();
        m_tutorial->retranslate();
        if (active)
            m_tutorial->start(step);
    }

    updateFilterLabel();
    applyFilter();
    refreshStatus();
}

void MainWindow::openAboutDialog()
{
    AboutDialog dialog(&m_theme, this);
    dialog.exec();
}

void MainWindow::checkForUpdates(bool manual)
{
    // A check is a network round trip, so the manual path reports its progress
    // and the automatic one stays silent unless there is something to say.
    m_updateCheckManual = manual;
    if (manual) {
        setStatusMessage(Vanta::tr("Checking for updates…"), 4000);
        m_updateDismissed = false;
        if (m_updateBanner)
            m_updateBanner->hideBanner();
    }
    m_updateChecker.checkForUpdates(QStringLiteral(VANTA_VERSION));
}

void MainWindow::handleUpdateAvailable(const UpdateRelease &release, const QString &currentVersion)
{
    if (m_updateDismissed || !m_updateBanner)
        return;
    m_updateBanner->showRelease(release, currentVersion);
    setStatusMessage(Vanta::tr("Vanta %1 is available.")
                         .arg(UpdateChecker::normaliseVersion(release.tagName)),
                     9000);
}

void MainWindow::openUpdatePage(const QString &url)
{
    if (url.isEmpty())
        return;
    if (!QDesktopServices::openUrl(QUrl(url)))
        warn(Vanta::tr("The release page could not be opened in a browser."));
}

void MainWindow::openRunnerInstallDialog()
{
    RunnerInstallDialog dialog(&m_theme, this);
    connect(&dialog, &RunnerInstallDialog::runnersChanged, this, [this] {
        setStatusMessage(Vanta::tr("Runner discovery refreshed."));
    });
    dialog.exec();
}

void MainWindow::openLibraryImportDialog()
{
    LibraryImportDialog dialog(&m_library, &m_theme, this);
    connect(&dialog, &LibraryImportDialog::gamesImportedList, this, &MainWindow::handleGamesImported);
    dialog.exec();
}

void MainWindow::handleGamesImported(const QList<Game> &imported)
{
    if (imported.isEmpty())
        return;

    refreshLibrary();
    setStatusMessage(Vanta::tr("Ported %n game(s).", nullptr, static_cast<int>(imported.size())));

    prepareAddedGames(imported);
}

void MainWindow::fetchMissingCovers()
{
    if (!m_coverFetcher)
        return;
    int count = 0;
    for (const Game &game : m_library.games()) {
        if (game.coverPath.trimmed().isEmpty()) {
            fetchCoverForGame(game.id, game.name);
            ++count;
        }
    }
    if (count > 0) {
        setStatusMessage(Vanta::tr("Queued cover lookups for %n game(s).", nullptr, count));
    } else {
        setStatusMessage(Vanta::tr("All games in the library already have covers."));
    }
}

void MainWindow::showContextMenu(const QString &gameId, const QPoint &globalPosition)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    const bool running = m_launcher.isRunning(gameId);

    QMenu menu(this);
    auto *playAction = menu.addAction(running ? Vanta::tr("Stop") : Vanta::tr("Play"));
    connect(playAction, &QAction::triggered, this, [this, gameId, running] {
        if (running)
            requestStop(gameId);
        else
            requestLaunch(gameId);
    });
    auto *detailsAction = menu.addAction(Vanta::tr("Details"));
    connect(detailsAction, &QAction::triggered, this, [this, gameId] { openDetailsDialog(gameId); });
    auto *editAction = menu.addAction(Vanta::tr("Edit…"));
    connect(editAction, &QAction::triggered, this, [this, gameId] { openEditDialog(gameId); });
    menu.addSeparator();
    auto *favoriteAction = menu.addAction(game.favorite ? Vanta::tr("Remove from favorites")
                                                        : Vanta::tr("Add to favorites"));
    connect(favoriteAction, &QAction::triggered, this, [this, gameId] { toggleFavorite(gameId); });
    QMenu *categoryMenu = menu.addMenu(Vanta::tr("Categories"));
    for (const QString &category : categoriesInUse(m_library.games())) {
        auto *action = categoryMenu->addAction(UiHelp::menuText(category));
        action->setCheckable(true);
        action->setChecked(game.categories.contains(category, Qt::CaseInsensitive));
        connect(action, &QAction::triggered, this, [this, gameId, category](bool checked) {
            setCategory(gameId, category, checked);
        });
    }
    if (!categoryMenu->isEmpty())
        categoryMenu->addSeparator();
    auto *newCategoryAction = categoryMenu->addAction(Vanta::tr("New category…"));
    connect(newCategoryAction, &QAction::triggered, this, [this, gameId] { addToNewCategory(gameId); });
    auto *scanAction = menu.addAction(Vanta::tr("Scan now"));
    connect(scanAction, &QAction::triggered, this, [this, gameId] { scanGame(gameId, true); });
    auto *onlineFixAction = menu.addAction(Vanta::tr("OnlineFix…"));
    connect(onlineFixAction, &QAction::triggered, this, [this, gameId] { openOnlineFixDialog(gameId); });
    if (game.platform == Platform::Windows || runnerSupportsBepInEx(game.runner)) {
        auto *modsAction = menu.addAction(Vanta::tr("Mods…"));
        connect(modsAction, &QAction::triggered, this, [this, gameId] { openModManager(gameId); });
    }
    auto *logsAction = menu.addAction(Vanta::tr("Logs…"));
    connect(logsAction, &QAction::triggered, this, [this, gameId] { openLogs(gameId); });
    auto *coverAction = menu.addAction(Vanta::tr("Choose cover art…"));
    connect(coverAction, &QAction::triggered, this, [this, gameId] { chooseCoverArt(gameId); });
    menu.addSeparator();
    auto *folderAction = menu.addAction(Vanta::tr("Open game folder"));
    connect(folderAction, &QAction::triggered, this, [this, gameId] { openGameFolder(gameId); });
    if (runnerIsWineLike(game.runner)) {
        auto *prefixAction = menu.addAction(Vanta::tr("Open prefix folder"));
        connect(prefixAction, &QAction::triggered, this, [this, gameId] { openGamePrefix(gameId); });
    }
    if (game.platform == Platform::Windows && !m_library.settings().profiles.isEmpty()) {
        QMenu *profileMenu = menu.addMenu(Vanta::tr("Apply profile"));
        for (const ConfigProfile &profile : m_library.settings().profiles) {
            const QString name = profile.name;
            auto *action = profileMenu->addAction(UiHelp::menuText(name));
            connect(action, &QAction::triggered, this, [this, gameId, name] { applyProfile(gameId, name); });
        }
    }
    QMenu *shortcutMenu = menu.addMenu(Vanta::tr("Create shortcut"));
    auto *menuShortcut = shortcutMenu->addAction(Vanta::tr("In the application menu"));
    connect(menuShortcut, &QAction::triggered, this, [this, gameId] {
        createShortcut(gameId, DesktopShortcut::Location::ApplicationMenu);
    });
    auto *desktopShortcut = shortcutMenu->addAction(Vanta::tr("On the desktop"));
    connect(desktopShortcut, &QAction::triggered, this, [this, gameId] {
        createShortcut(gameId, DesktopShortcut::Location::Desktop);
    });
    menu.addSeparator();
    auto *removeAction = menu.addAction(Vanta::tr("Remove from library"));
    connect(removeAction, &QAction::triggered, this, [this, gameId] { removeGame(gameId); });

    menu.exec(globalPosition);
}

void MainWindow::showTutorial(int startIndex)
{
    showTutorialSteps();
    m_tutorial->start(startIndex);
}

void MainWindow::showTutorialSteps()
{
    QList<TutorialOverlay::Step> steps;

    TutorialOverlay::Step welcome;
    welcome.title = Vanta::tr("Welcome to Vanta");
    welcome.body = Vanta::tr("Vanta keeps your local game library in one place and launches native, Wine, and "
                                  "Proton games without hiding what it does. This short tour points out the main "
                                  "parts of the window. You can leave at any time and reopen it from the sidebar.");
    welcome.showLogo = true;
    steps.append(welcome);

    TutorialOverlay::Step sidebarStep;
    sidebarStep.target = m_sidebar;
    sidebarStep.title = Vanta::tr("Library filters");
    sidebarStep.body = Vanta::tr("The sidebar groups your games by source, runner, platform, and scan status. "
                                      "Groups collapse when you click their header, and Vanta can remember that "
                                      "layout. Settings, this tutorial, and About live at the bottom.");
    sidebarStep.targetHint = Vanta::tr("Click a filter to narrow the library instantly.");
    steps.append(sidebarStep);

    TutorialOverlay::Step searchStep;
    searchStep.target = m_searchContainer;
    searchStep.title = Vanta::tr("Search and filter");
    searchStep.body = Vanta::tr("Search matches names, sources, runners, and paths. The filter button adds "
                                     "compatibility and installation filters on top of the current sidebar "
                                     "selection.");
    searchStep.targetHint = Vanta::tr("Filters combine with the active sidebar item.");
    steps.append(searchStep);

    TutorialOverlay::Step addStep;
    addStep.target = m_addButton;
    addStep.title = Vanta::tr("Add a game");
    addStep.body = Vanta::tr("Point Vanta at a folder or an executable you already have. Vanta never downloads "
                                  "games. Adding a game also runs a read-only scan when automatic scanning is "
                                  "enabled, so runner and fix detection is available immediately.");
    addStep.targetHint = Vanta::tr("The editor has tabs for general details, the runner, OnlineFix, and environment variables.");
    steps.append(addStep);

    TutorialOverlay::Step viewStep;
    viewStep.target = m_viewOptionsButton;
    viewStep.title = Vanta::tr("Change the view");
    viewStep.body = Vanta::tr("Switch between the cover grid and a compact table, resize covers, and toggle "
                                   "badges or subtle animations. Right-click any game for launch, edit, scan, and "
                                   "favourite actions.");
    viewStep.targetHint = Vanta::tr("The small arrow opens more view options.");
    steps.append(viewStep);

    TutorialOverlay::Step fixStep;
    fixStep.title = Vanta::tr("OnlineFix is supported, not guaranteed");
    fixStep.body = Vanta::tr("Vanta can detect OnlineFix signature files and apply the launcher-side behaviour "
                                  "of OnlineFix Linux: INI updates with backups, the FreeTP app-id swap, "
                                  "ExtraProtection set to false, and launch-only Wine DLL overrides. Detection is "
                                  "not proof that a fix works, and Vanta never patches game binaries or downloads "
                                  "fix files.");
    fixStep.showLogo = true;
    steps.append(fixStep);

    TutorialOverlay::Step runnerStep;
    runnerStep.title = Vanta::tr("Runners are discovered automatically");
    runnerStep.body = Vanta::tr("Vanta finds Wine and Proton builds from Steam, Lutris, Heroic, Bottles, and its "
                                     "own runner folder. If you need a new runner, the runner dialog can install Wine "
                                     "through your package manager or download portable Wine and GE-Proton builds "
                                     "from their official GitHub releases.");
    runnerStep.targetHint = Vanta::tr("Open Settings → Runners, or use the main menu, to install a runner.");
    steps.append(runnerStep);

    TutorialOverlay::Step doneStep;
    doneStep.title = Vanta::tr("You are ready");
    doneStep.body = Vanta::tr("Double-click a card to launch. Vanta tracks playtime and the last played time, "
                                   "keeps launch diagnostics for failures, and stops games cleanly, including the "
                                   "Wine prefix when needed. Reopen this tour from the sidebar whenever you want.");
    doneStep.showLogo = true;
    steps.append(doneStep);

    m_tutorial->setSteps(steps);
    if (!m_tutorial->isVisible()) {
        disconnect(m_tutorial, &TutorialOverlay::finished, this, nullptr);
        connect(m_tutorial, &TutorialOverlay::finished, this, [this] {
            AppSettings settings = m_library.settings();
            settings.tutorialCompleted = true;
            m_library.updateSettings(settings);
        });
    }
}

OnlineFixInfo MainWindow::onlineFixInfoFor(const Game &game) const
{
    const ScanResult *result = m_scanner.resultFor(game.id);
    if (result && result->onlineFix.detected)
        return result->onlineFix;

    const QString directory = game.effectiveDirectory();
    OnlineFixInfo info;
    if (!directory.isEmpty())
        info = OnlineFixDetector::detect(
            game.executable.isEmpty() ? directory : QFileInfo(game.executable).absolutePath(), directory);
    if (!info.detected && game.fixKind != FixKind::Unknown) {
        info.detected = true;
        info.kind = game.fixKind;
        info.realAppId = game.realAppId;
        info.fakeAppId = game.fakeAppId;
        info.fixPath = game.fixPath;
        info.photonLauncherDir = game.photonLauncherDir;
    }
    // The scan result wins, but a stored app id is still usable when the scan
    // did not read one; this previously ran only when the stored value was
    // empty, which is the one case where it does nothing.
    if (info.realAppId.isEmpty() && !game.realAppId.isEmpty())
        info.realAppId = game.realAppId;
    if (info.fakeAppId.isEmpty() && !game.fakeAppId.isEmpty())
        info.fakeAppId = game.fakeAppId;
    return info;
}

void MainWindow::requestLaunch(const QString &gameId, bool applyOnlineFix)
{
    if (m_launcher.isRunning(gameId)) {
        setStatusMessage(Vanta::tr("This game is already running."));
        return;
    }
    if (m_launcher.isShuttingDown(gameId)) {
        setStatusMessage(Vanta::tr("The previous session is still shutting down. Try again in a moment."));
        return;
    }
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    if (game.executable.trimmed().isEmpty() && !runnerIsWineLike(game.runner)) {
        warn(Vanta::tr("Set an executable for this game before launching it."));
        return;
    }

    m_pendingGameId = gameId;
    m_pendingDiagnostics.clear();
    m_launchCancelled = false;
    m_pendingInfo = onlineFixInfoFor(game);
    m_pendingApplyFix = false;
    m_pendingUmuPrompted = false;
    m_pendingSteamSkipped = false;

    if (game.runner == RunnerType::Native || game.runner == RunnerType::Flatpak) {
        continueLaunchWithPolicy(gameId, m_pendingInfo, false);
        return;
    }
    if (game.onlineFixMode == OnlineFixMode::Disabled) {
        continueLaunchWithPolicy(gameId, m_pendingInfo, false);
        return;
    }

    // An explicit request (the Launch button in the detail strip) applies the fix
    // without asking, which is what "OnlineFix enabled by default" means.
    if (applyOnlineFix) {
        continueLaunchWithPolicy(gameId, m_pendingInfo, true);
        return;
    }

    const OnlineFixPrompt policy = m_library.settings().onlineFixPrompt;
    const bool detected = m_pendingInfo.detected || game.onlineFixMode == OnlineFixMode::Force;
    if (!detected && game.onlineFixMode == OnlineFixMode::Auto) {
        continueLaunchWithPolicy(gameId, m_pendingInfo, false);
        return;
    }

    if (policy == OnlineFixPrompt::NeverApply) {
        continueLaunchWithPolicy(gameId, m_pendingInfo, false);
        return;
    }
    if (policy == OnlineFixPrompt::AlwaysApply) {
        continueLaunchWithPolicy(gameId, m_pendingInfo, true);
        return;
    }

    const OnlineFixDialog::LaunchChoice choice =
        OnlineFixDialog::promptForLaunch(game, m_pendingInfo, &m_theme, this);
    if (choice == OnlineFixDialog::LaunchChoice::Cancel) {
        setStatusMessage(Vanta::tr("Launch cancelled."));
        return;
    }
    continueLaunchWithPolicy(gameId, m_pendingInfo,
                             choice == OnlineFixDialog::LaunchChoice::Apply);
}

void MainWindow::continueLaunchWithPolicy(const QString &gameId, const OnlineFixInfo &info, bool applyFix)
{
    m_pendingApplyFix = applyFix;

    // umu-launcher is the one wrapper Vanta can install itself, so a launch
    // that needs it asks before falling back to plain Proton. Once per launch
    // is enough: the answer is either installed or a deliberate skip.
    if (!m_pendingUmuPrompted) {
        m_pendingUmuPrompted = true;
        const Game game = m_library.gameById(gameId);
        if (game.runner == RunnerType::Proton && game.umuEnabled(m_library.settings())
            && UmuLauncher::executable().isEmpty()) {
            // Live detection can know the real app id before the library
            // stores it, and that is the id the launch will use.
            QString appId = UmuLauncher::normalizeAppId(info.realAppId);
            if (appId.isEmpty())
                appId = UmuLauncher::lookupAppIdFor(game);
            if (!UmuInstallDialog::offer(game.name, appId, &m_theme, this))
                setStatusMessage(Vanta::tr("Launching without umu-launcher."), 8000);
        }
    }

    if (applyFix && m_library.settings().requireSteamForOnlineFix) {
        runSteamPrecondition();
        return;
    }
    applyPatchesAndLaunch();
}

void MainWindow::runSteamPrecondition()
{
    // Steam already running: nothing to ask, go straight to the launch.
    if (SteamIntegration::steamIsRunning()) {
        applyPatchesAndLaunch();
        return;
    }

    // Steam is closed. Ask the user instead of starting the client behind their back.
    const Game game = m_library.gameById(m_pendingGameId);
    const SteamPromptDialog::Choice choice = SteamPromptDialog::prompt(game.name, &m_theme, this);
    switch (choice) {
    case SteamPromptDialog::Choice::Cancel:
        setStatusMessage(Vanta::tr("Launch cancelled."));
        return;
    case SteamPromptDialog::Choice::PlayWithoutSteam:
        m_pendingSteamSkipped = true;
        setStatusMessage(Vanta::tr("Launching without Steam. Online play will not work."), 9000);
        applyPatchesAndLaunch();
        return;
    case SteamPromptDialog::Choice::OpenSteam:
        m_pendingSteamSkipped = false;
        startSteamAndWait();
        return;
    }
}

void MainWindow::createLaunchDialog(const QString &gameId, const QString &gameName)
{
    if (m_launchDialog)
        return;
    m_launchDialog = new LaunchProgressDialog(gameName, &m_theme, this);
    connect(m_launchDialog, &LaunchProgressDialog::cancelRequested, this, [this] {
        m_launchCancelled = true;
        if (m_steamPrecondition)
            m_steamPrecondition->cancel();
        closeLaunchDialog();
        setStatusMessage(Vanta::tr("Launch cancelled."));
    });
    connect(m_launchDialog, &LaunchProgressDialog::logRequested, this, [this, gameId](const QString &path) {
        openLogs(gameId, path);
    });
    // A dialog left open by a failure is closed by the user. It has to go then:
    // the next launch would otherwise report into the hidden one.
    LaunchProgressDialog *dialog = m_launchDialog;
    connect(dialog, &QDialog::finished, this, [this, dialog] {
        if (m_launchDialog == dialog)
            m_launchDialog.clear();
        dialog->deleteLater();
    });
    m_launchDialog->show();
}

void MainWindow::startSteamAndWait()
{
    closeLaunchDialog();
    createLaunchDialog(m_pendingGameId, m_library.gameById(m_pendingGameId).name);
    m_launchDialog->setMessage(Vanta::tr("Starting Steam…"));
    m_launchDialog->setIndeterminate();
    m_launchDialog->setDetail(Vanta::tr("Vanta will launch the game once Steam is running and signed in."));

    m_steamPrecondition = new SteamPrecondition(this);
    connect(m_steamPrecondition, &SteamPrecondition::progress, this, [this](const QString &message) {
        if (m_launchDialog)
            m_launchDialog->setMessage(message);
    });
    connect(m_steamPrecondition, &SteamPrecondition::ready, this, [this] {
        if (m_launchCancelled)
            return;
        applyPatchesAndLaunch();
    });
    connect(m_steamPrecondition, &SteamPrecondition::failed, this, [this](const QString &message) {
        if (m_launchCancelled)
            return;
        abortLaunch(message);
    });
    m_steamPrecondition->ensureRunning();
}

void MainWindow::applyPatchesAndLaunch()
{
    if (m_launchCancelled)
        return;
    if (m_pendingGameId.isEmpty())
        return;

    bool found = false;
    const Game game = m_library.gameById(m_pendingGameId, &found);
    if (!found) {
        abortLaunch(Vanta::tr("The game is no longer in the library."));
        return;
    }

    m_pendingDiagnostics.clear();
    if (m_pendingApplyFix) {
        if (m_pendingSteamSkipped) {
            m_pendingDiagnostics.append(
                Vanta::tr("Steam is not running. Online features will not work for this session."));
        }
        const OnlineFixInfo info = onlineFixInfoFor(game);
        createLaunchDialog(game.id, game.name);
        m_launchDialog->setMessage(Vanta::tr("Applying OnlineFix configuration…"));
        m_launchDialog->setIndeterminate();
        const PatchResult patch = OnlineFixPatcher::apply(game, info);
        m_pendingDiagnostics.append(patch.diagnostics);
        for (const QString &file : patch.writtenFiles)
            m_pendingDiagnostics.append(Vanta::tr("Wrote: %1").arg(file));
        for (const QString &file : patch.backedUpFiles)
            m_pendingDiagnostics.append(Vanta::tr("Backup: %1").arg(file));
        for (const QString &error : patch.errors)
            m_pendingDiagnostics.append(Vanta::tr("Error: %1").arg(error));
        if (!patch.ok) {
            const QString detail = patch.errors.isEmpty()
                ? Vanta::tr("The OnlineFix configuration could not be updated.")
                : patch.errors.join(QLatin1Char('\n'));
            abortLaunch(Vanta::tr("OnlineFix configuration failed. The launch was stopped before starting the game."),
                        detail);
            return;
        }
        if (m_launchDialog)
            m_launchDialog->setDetail(m_pendingDiagnostics.join(QLatin1Char('\n')));
    }

    performLaunch();
}

void MainWindow::performLaunch()
{
    bool found = false;
    const Game game = m_library.gameById(m_pendingGameId, &found);
    if (!found) {
        abortLaunch(Vanta::tr("The game is no longer in the library."));
        return;
    }

    const OnlineFixInfo info = onlineFixInfoFor(game);
    QString error;
    const ScanResult *scanResult = m_scanner.resultFor(game.id);
    bool bepinexDetected = scanResult && scanResult->bepinexDetected;
    // The scan cache can be older than a mod installation made in the mod
    // manager, so confirm with the live detector before deciding on winhttp=n,b.
    if (!bepinexDetected)
        bepinexDetected = BepInEx::detect(game.effectiveDirectory(), game.executable).isValid();
    const LaunchPlan plan = LaunchPlanBuilder::build(game, m_library.settings(), info, m_pendingApplyFix,
                                                     bepinexDetected, &error);
    if (!plan.isValid()) {
        abortLaunch(error.isEmpty() ? Vanta::tr("The launch plan could not be built.") : error);
        return;
    }

    createLaunchDialog(game.id, game.name);
    m_launchDialog->setMessage(Vanta::tr("Starting the game…"));
    m_launchDialog->setIndeterminate();
    QStringList detail = m_pendingDiagnostics;
    detail.append(plan.diagnostics);
    if (!plan.steamRuntimeRequested && !plan.composedOverrides.isEmpty())
        detail.append(QStringLiteral("WINEDLLOVERRIDES: %1").arg(plan.composedOverrides));
    m_launchDialog->setDetail(detail.join(QLatin1Char('\n')));

    QString launchError;
    if (!m_launcher.launch(game, plan, &launchError)) {
        abortLaunch(launchError.isEmpty() ? Vanta::tr("The game could not be started.") : launchError,
                    plan.summary());
        return;
    }

    m_pendingGameId.clear();
    m_pendingInfo = OnlineFixInfo();
    m_pendingApplyFix = false;
    m_pendingUmuPrompted = false;
    m_pendingDiagnostics.clear();
    updateRunningState();
}

void MainWindow::requestStop(const QString &gameId)
{
    if (!m_launcher.isRunning(gameId))
        return;
    m_launcher.stopGame(gameId);
    updateRunningState();
}

void MainWindow::abortLaunch(const QString &message, const QString &detail)
{
    m_pendingGameId.clear();
    m_pendingApplyFix = false;
    m_pendingUmuPrompted = false;
    m_pendingDiagnostics.clear();
    if (m_launchDialog) {
        m_launchDialog->showFailure(message);
        if (!detail.isEmpty())
            m_launchDialog->setDetail(detail);
        return;
    }
    showDiagnostics(Vanta::tr("Launch failed"), message, detail);
}

void MainWindow::closeLaunchDialog()
{
    if (m_launchDialog)
        m_launchDialog->finishAndClose();
}

void MainWindow::showDiagnostics(const QString &title, const QString &message, const QString &detail)
{
    QMessageBox box(this);
    box.setIcon(QMessageBox::Critical);
    box.setWindowTitle(title);
    box.setText(message);
    if (!detail.trimmed().isEmpty())
        box.setDetailedText(detail);
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

void MainWindow::handleGameFinished(const QString &gameId, qint64 elapsedSeconds, int exitCode,
                                    bool crashed, bool stopped, const QString &diagnostic,
                                    const QString &logPath)
{
    bool found = false;
    Game game = m_library.gameById(gameId, &found);
    if (found) {
        if (elapsedSeconds > 0)
            game.playtimeSeconds += elapsedSeconds;
        game.lastPlayed = QDateTime::currentDateTime();
        game.modifiedAt = game.lastPlayed;
        m_library.updateGame(game);
    }
    updateRunningState();
    if (stopped) {
        setStatusMessage(Vanta::tr("Game stopped."));
        return;
    }
    if (crashed) {
        const QString name = found ? game.name : Vanta::tr("The game");
        setStatusMessage(Vanta::tr("The game exited unexpectedly (code %1).").arg(exitCode), 12000);
        // A folder copied into the library never had Steam run the game's
        // installscript, so the prefix can lack a runtime the game links
        // against. When the output points at one and the game ships its
        // installer, offering to run it is more useful than the log question.
        if (found) {
            const QVector<RuntimeKind> missing = Prerequisites::missingRuntimes(diagnostic);
            if (!missing.isEmpty()) {
                const QVector<RuntimeInstaller> installers =
                    Prerequisites::installersFor(game.effectiveDirectory(), missing);
                if (!installers.isEmpty()) {
                    offerMissingRuntimes(game, missing, installers);
                    return;
                }
            }
        }
        if (logPath.isEmpty()) {
            showDiagnostics(Vanta::tr("Game exited unexpectedly"),
                            Vanta::tr("%1 exited with code %2. Diagnostics from the launch are below.")
                                .arg(name).arg(exitCode),
                            diagnostic);
            return;
        }
        const auto reply = QMessageBox::question(
            this, Vanta::tr("Game exited unexpectedly"),
            Vanta::tr("%1 exited with code %2. Vanta saved the launch log, including everything the "
                           "runner printed, so you can see what happened.\n\nOpen the log now?")
                .arg(name).arg(exitCode),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (reply == QMessageBox::Yes)
            openLogs(gameId, logPath);
        return;
    }
    setStatusMessage(Vanta::tr("Game closed."));
}

void MainWindow::offerMissingRuntimes(const Game &game, const QVector<RuntimeKind> &detected,
                                      const QVector<RuntimeInstaller> &installers)
{
    // The runtime the output points at is marked, and the installers the folder
    // ships for the others are listed without that mark, so the offer says what
    // was read and what else is available instead of implying all of it is
    // known to be missing.
    QStringList lines;
    for (const RuntimeInstaller &installer : installers) {
        const QString entry = Vanta::tr("%1 — %2")
                                  .arg(runtimeDisplayName(installer.kind),
                                       QFileInfo(installer.path).fileName());
        lines.append(detected.contains(installer.kind)
                         ? Vanta::tr("%1 (the output points at this)").arg(entry)
                         : entry);
    }
    const auto reply = QMessageBox::question(
        this, Vanta::tr("Missing software"),
        Vanta::tr("Vanta read the output of the failed launch and it points at software the "
                  "game's prefix is missing. The game's folder ships installers that can add "
                  "it:\n\n%1\n\nRun them in the game's prefix now?")
            .arg(lines.join(QLatin1Char('\n'))),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (reply != QMessageBox::Yes)
        return;

    m_runtimeGameId = game.id;
    m_pendingRuntimeInstallers = installers;
    m_runtimeInstallerIndex = 0;
    m_runtimeInstallerFailed = false;
    m_runtimeCancelled = false;
    m_runtimeInstallerLog.clear();
    startNextRuntimeInstaller();
}

void MainWindow::startNextRuntimeInstaller()
{
    if (m_runtimeCancelled)
        return;
    if (m_runtimeInstallerIndex >= m_pendingRuntimeInstallers.size()) {
        if (m_runtimeDialog) {
            if (m_runtimeInstallerFailed)
                m_runtimeDialog->showFailure(
                    Vanta::tr("At least one installer did not finish. What each installer printed is "
                              "above; Vanta cannot tell whether the game starts now."));
            else
                m_runtimeDialog->showSuccess(Vanta::tr("The installers finished. Try launching the game again."));
        }
        setStatusMessage(m_runtimeInstallerFailed ? Vanta::tr("The installers did not all finish.")
                                                  : Vanta::tr("The installers finished."));
        m_pendingRuntimeInstallers.clear();
        m_runtimeGameId.clear();
        return;
    }

    bool found = false;
    const Game game = m_library.gameById(m_runtimeGameId, &found);
    if (!found) {
        if (m_runtimeDialog)
            m_runtimeDialog->showFailure(Vanta::tr("The game is no longer in the library."));
        m_pendingRuntimeInstallers.clear();
        m_runtimeGameId.clear();
        return;
    }

    const RuntimeInstaller installer = m_pendingRuntimeInstallers.at(m_runtimeInstallerIndex);
    if (!m_runtimeDialog) {
        m_runtimeDialog = new LaunchProgressDialog(game.name, &m_theme, this);
        connect(m_runtimeDialog, &LaunchProgressDialog::cancelRequested, this, [this] {
            // Cancelling stops the whole run: the remaining installers are
            // dropped rather than queued behind a prefix the user asked to
            // leave alone.
            m_runtimeCancelled = true;
            m_pendingRuntimeInstallers.clear();
            if (m_runtimeRunner)
                m_runtimeRunner->cancel();
            if (m_runtimeDialog)
                m_runtimeDialog->showFailure(Vanta::tr("Installation cancelled."));
        });
        // The dialog outlives the run until the user closes it, so it is
        // destroyed on close instead of being reused by the next failure.
        connect(m_runtimeDialog, &QDialog::finished, this, [this] {
            if (m_runtimeDialog) {
                m_runtimeDialog->deleteLater();
                m_runtimeDialog.clear();
            }
        });
        m_runtimeDialog->show();
    }

    m_runtimeDialog->setMessage(Vanta::tr("Installing %1...").arg(runtimeDisplayName(installer.kind)));
    m_runtimeDialog->setIndeterminate();
    // The detail accumulates, so the next installer does not erase what the
    // previous one printed.
    if (!m_runtimeInstallerLog.isEmpty())
        m_runtimeInstallerLog += QLatin1Char('\n');
    m_runtimeInstallerLog +=
        Vanta::tr("Running %1 in the game's prefix. This can take a few minutes.")
            .arg(QFileInfo(installer.path).fileName());
    m_runtimeDialog->setDetail(m_runtimeInstallerLog);

    QString error;
    if (!m_runtimeRunner->start(game, m_library.settings(), installer, &error)) {
        m_runtimeInstallerFailed = true;
        ++m_runtimeInstallerIndex;
        // The error joins the accumulated log rather than replacing it, so a
        // failure to start one installer does not erase what the previous one
        // printed.
        if (!m_runtimeInstallerLog.isEmpty())
            m_runtimeInstallerLog += QLatin1Char('\n');
        m_runtimeInstallerLog += error;
        if (m_runtimeDialog)
            m_runtimeDialog->setDetail(m_runtimeInstallerLog);
        startNextRuntimeInstaller();
    }
}

void MainWindow::handleRuntimeInstallerFinished(bool ok, int exitCode, const QString &summary,
                                                const QString &output)
{
    Q_UNUSED(exitCode);
    if (m_runtimeCancelled)
        return;
    if (!ok)
        m_runtimeInstallerFailed = true;
    if (m_runtimeDialog) {
        if (!m_runtimeInstallerLog.isEmpty())
            m_runtimeInstallerLog += QLatin1Char('\n');
        m_runtimeInstallerLog += summary;
        if (!output.isEmpty())
            m_runtimeInstallerLog += QLatin1Char('\n') + output;
        m_runtimeDialog->setDetail(m_runtimeInstallerLog);
    }
    ++m_runtimeInstallerIndex;
    startNextRuntimeInstaller();
}

void MainWindow::updateRunningState()
{
    m_running.clear();
    const QStringList ids = m_launcher.runningGameIds();
    for (const QString &id : ids)
        m_running.insert(id);
    if (m_libraryView)
        m_libraryView->setRunningGames(ids);
    if (m_bigPicture)
        m_bigPicture->setRunningGames(ids);
    if (m_selectionBar) {
        m_selectionBar->setRunning(!m_selectedGameId.isEmpty()
                                   && m_running.contains(m_selectedGameId));
    }
    refreshStatus();
}

void MainWindow::toggleFavorite(const QString &gameId)
{
    bool found = false;
    Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    game.favorite = !game.favorite;
    game.modifiedAt = QDateTime::currentDateTime();
    m_library.updateGame(game);
    setStatusMessage(game.favorite ? Vanta::tr("Added to favorites.") : Vanta::tr("Removed from favorites."));
}

void MainWindow::setCategory(const QString &gameId, const QString &category, bool member)
{
    bool found = false;
    Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    QStringList categories;
    for (const QString &existing : game.categories) {
        if (existing.compare(category, Qt::CaseInsensitive) != 0)
            categories.append(existing);
    }
    if (member)
        categories.append(category);
    game.categories = categories;
    if (!m_library.updateGame(game))
        return;
    setStatusMessage(member ? Vanta::tr("Added %1 to “%2”.").arg(game.name, category)
                            : Vanta::tr("Removed %1 from “%2”.").arg(game.name, category));
}

void MainWindow::addToNewCategory(const QString &gameId)
{
    bool accepted = false;
    const QString text = QInputDialog::getText(this, Vanta::tr("New category"), Vanta::tr("Category name"),
                                               QLineEdit::Normal, QString(), &accepted);
    if (!accepted)
        return;
    const QStringList names = categoriesFromText(text, categoriesInUse(m_library.games()));
    for (const QString &name : names)
        setCategory(gameId, name, true);
}

void MainWindow::removeGame(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(Vanta::tr("Remove game"));
    box.setText(Vanta::tr("Remove %1 from the library?").arg(game.name));
    box.setInformativeText(Vanta::tr("Game files are not touched. Only the library entry, its cached scan result "
                                          "and the shortcuts Vanta made for it are removed."));
    box.setStandardButtons(QMessageBox::Cancel | QMessageBox::Yes);
    box.setDefaultButton(QMessageBox::Cancel);
    if (box.exec() != QMessageBox::Yes)
        return;

    m_scanner.invalidate(gameId);
    if (m_launcher.isRunning(gameId))
        m_launcher.stopGame(gameId);
    if (!m_library.removeGame(gameId)) {
        warn(Vanta::tr("The game could not be removed from the library."));
        return;
    }
    // A shortcut without its entry could only report that the game is gone.
    DesktopShortcut::removeAll(gameId);
    if (m_selectedGameId == gameId)
        m_selectedGameId.clear();
    setStatusMessage(Vanta::tr("Removed %1.").arg(game.name));
}

void MainWindow::openGameFolder(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    QString path = game.effectiveDirectory();
    if (path.isEmpty())
        path = QFileInfo(game.executable).absolutePath();
    showGameInFileManager(path);
}

void MainWindow::openGamePrefix(const QString &gameId)
{
    bool found = false;
    const Game game = m_library.gameById(gameId, &found);
    if (!found)
        return;
    const QString prefix = LaunchPlanBuilder::effectiveWinePrefix(game);
    if (prefix.isEmpty()) {
        warn(Vanta::tr("This game has no configured Wine prefix."));
        return;
    }
    if (!QDir().mkpath(prefix)) {
        warn(Vanta::tr("The prefix folder does not exist yet and could not be created."));
        return;
    }
    showGameInFileManager(prefix);
}

void MainWindow::showGameInFileManager(const QString &path)
{
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        warn(Vanta::tr("The folder no longer exists: %1").arg(path));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_running.isEmpty() && !m_shuttingDown) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle(Vanta::tr("Quit Vanta"));
        box.setText(Vanta::tr("%n game(s) still running. Quit anyway?", nullptr, static_cast<int>(m_running.size())));
        box.setInformativeText(Vanta::tr("Running games will be stopped."));
        box.setStandardButtons(QMessageBox::Cancel | QMessageBox::Yes);
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }
    m_shuttingDown = true;
    if (m_steamPrecondition) {
        m_steamPrecondition->cancel();
        m_steamPrecondition->deleteLater();
        m_steamPrecondition = nullptr;
    }
    m_launcher.shutdown();
    m_scanner.saveCache();
    saveWindowState();
    event->accept();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && m_tutorial && m_tutorial->isVisible()) {
        if (QWidget *central = centralWidget())
            m_tutorial->setGeometry(central->rect());
    }
}
