#pragma once

#include "Common.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QWidget;
class ThemeManager;
class UmuFixLookup;
class UmuInstaller;

// Offered when a launch needs umu-launcher and it is not installed. The
// dialog says what the fix index does and does not confirm for this game, and
// an install only happens when the user presses the button.
class UmuInstallDialog : public VantaDialog
{
    Q_OBJECT

public:
    UmuInstallDialog(const QString &gameName, const QString &appId, ThemeManager *theme, QWidget *parent = nullptr);

    bool installed() const { return m_installed; }

    // Returns true only when the user installed umu-launcher here.
    static bool offer(const QString &gameName, const QString &appId, ThemeManager *theme, QWidget *parent);

protected:
    void reject() override;

private:
    void buildUi(const QString &gameName);
    void setBusy(bool busy);
    void setStatus(const QString &text, const QString &kind = QString());
    void onLookupFinished(const QString &appId, bool found, const QString &error);
    void showCompleted(const QString &message);
    void showFailure(const QString &message);

    UmuInstaller *m_installer = nullptr;
    UmuFixLookup *m_lookup = nullptr;
    QLabel *m_bodyLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_installButton = nullptr;
    QPushButton *m_declineButton = nullptr;
    bool m_installed = false;
};
