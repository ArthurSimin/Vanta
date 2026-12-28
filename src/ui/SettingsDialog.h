#pragma once

#include "Common.h"
#include "Game.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class GameLibrary;
class ThemeManager;
class UmuInstaller;

class SettingsDialog : public VantaDialog
{
    Q_OBJECT

public:
    SettingsDialog(const AppSettings &settings, ThemeManager *theme, GameLibrary *library = nullptr, QWidget *parent = nullptr);

    AppSettings resultSettings() const { return m_settings; }
    bool replayTutorialRequested() const { return m_replayTutorial; }

signals:
    void runnersChanged();
    void libraryChanged();
    void gamesImported(const QList<Game> &games);

private:
    void buildUi();
    void loadFromSettings();
    void saveAndAccept();
    void browseWine();
    void addProtonPath();
    void removeProtonPath();
    void openRunnersDialog();
    void openImportDialog();
    void refreshIcons();
    void applyThemePreview();
    void applyThemeChoice(ThemeChoice choice);
    void refreshRunnerSummary();
    void refreshToolsUi();
    void refreshDefaultBuilds();
    void refreshProfiles();
    void removeSelectedProfile();
    // The single defaults only count while no profile is chosen.
    void updateDefaultsEnabled();
    // The settings with the runner paths as they are typed right now, so the
    // build lists follow edits that were not saved yet.
    AppSettings runnerProbe() const;

    AppSettings m_settings;
    ThemeManager *m_theme = nullptr;
    GameLibrary *m_library = nullptr;
    ThemeChoice m_originalTheme = ThemeChoice::System;
    bool m_replayTutorial = false;

    QComboBox *m_themeCombo = nullptr;
    QComboBox *m_languageCombo = nullptr;
    QCheckBox *m_animationsCheck = nullptr;
    QComboBox *m_coverSizeCombo = nullptr;
    QComboBox *m_viewModeCombo = nullptr;
    QComboBox *m_sortCombo = nullptr;
    QCheckBox *m_ascendingCheck = nullptr;
    QCheckBox *m_badgesCheck = nullptr;
    QCheckBox *m_rememberSidebarCheck = nullptr;
    QCheckBox *m_rememberGroupsCheck = nullptr;
    QCheckBox *m_autoScanCheck = nullptr;
    QCheckBox *m_rescanCheck = nullptr;
    QSpinBox *m_depthSpin = nullptr;
    QSpinBox *m_limitSpin = nullptr;
    QComboBox *m_onlineFixPromptCombo = nullptr;
    QCheckBox *m_requireSteamCheck = nullptr;
    QLineEdit *m_winePathEdit = nullptr;
    QListWidget *m_protonList = nullptr;
    QLabel *m_runnerSummary = nullptr;
    QComboBox *m_wineLogCombo = nullptr;
    QComboBox *m_defaultProfileCombo = nullptr;
    QListWidget *m_profileList = nullptr;
    QPushButton *m_removeProfileButton = nullptr;
    QComboBox *m_defaultRunnerCombo = nullptr;
    QComboBox *m_defaultBuildCombo = nullptr;
    // Remembered per runner, so switching the runner back and forth in the
    // dialog does not lose the other runner's choice.
    QString m_defaultProtonChoice;
    QString m_defaultWineChoice;
    QCheckBox *m_defaultWineD3DCheck = nullptr;
    QCheckBox *m_defaultWaylandCheck = nullptr;
    QCheckBox *m_defaultOverlayCheck = nullptr;
    QCheckBox *m_defaultSteamRuntimeCheck = nullptr;
    QLabel *m_dataPaths = nullptr;
    QCheckBox *m_defaultUmuCheck = nullptr;
    QCheckBox *m_defaultGameModeCheck = nullptr;
    QCheckBox *m_defaultMangoHudCheck = nullptr;
    QCheckBox *m_defaultGamescopeCheck = nullptr;
    QLineEdit *m_defaultGamescopeArgsEdit = nullptr;
    QLabel *m_umuToolsStatus = nullptr;
    QPushButton *m_umuInstallButton = nullptr;
    QPushButton *m_umuRemoveButton = nullptr;
    UmuInstaller *m_umuInstaller = nullptr;
    QCheckBox *m_fetchCoversCheck = nullptr;
    QLineEdit *m_coverApiKeyEdit = nullptr;
    QPushButton *m_replayButton = nullptr;
    QPushButton *m_runnersButton = nullptr;
    QPushButton *m_portButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_saveButton = nullptr;
};
