#include "UmuInstallDialog.h"
#include "I18n.h"
#include "UmuFixLookup.h"
#include "UmuInstaller.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

UmuInstallDialog::UmuInstallDialog(const QString &gameName, const QString &appId, ThemeManager *theme,
                                   QWidget *parent)
    : VantaDialog(Vanta::tr("Install umu-launcher"), theme, parent)
    , m_installer(new UmuInstaller(this))
    , m_lookup(new UmuFixLookup(this))
{
    setObjectName(QStringLiteral("umuInstallDialog"));
    setMinimumWidth(560);
    buildUi(gameName);

    connect(m_installer, &UmuInstaller::busyChanged, this, &UmuInstallDialog::setBusy);
    connect(m_installer, &UmuInstaller::progress, this, [this](const QString &message) {
        setStatus(message);
    });
    connect(m_installer, &UmuInstaller::finished, this, &UmuInstallDialog::showCompleted);
    connect(m_installer, &UmuInstaller::failed, this, &UmuInstallDialog::showFailure);
    connect(m_lookup, &UmuFixLookup::finished, this, &UmuInstallDialog::onLookupFinished);
    // Settings opens the dialog without a game, and there is nothing to look
    // up there. A game with no real Steam app id still reaches the lookup so
    // the dialog can say the index cannot be checked.
    if (gameName.trimmed().isEmpty()) {
        m_statusLabel->setVisible(false);
    } else {
        m_lookup->check(appId);
    }
}

void UmuInstallDialog::buildUi(const QString &gameName)
{
    auto *layout = new QVBoxLayout;
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(12);

    const QString offer = gameName.trimmed().isEmpty()
        ? Vanta::tr("umu-launcher is not installed. Vanta can install it for you without root access.")
        : Vanta::tr("%1 is set to run through umu-launcher, which is not installed. "
                    "Vanta can install it for you without root access.")
              .arg(gameName);
    auto *bodyLabel = new QLabel(offer, this);
    bodyLabel->setWordWrap(true);
    layout->addWidget(bodyLabel);

    m_statusLabel = new QLabel(Vanta::tr("Checking whether this game has an entry in the umu fix database…"), this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setProperty("class", QStringLiteral("muted"));
    layout->addWidget(m_statusLabel);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);
    m_progress->setVisible(false);
    layout->addWidget(m_progress);

    // Settings opens the dialog without a game and never runs the lookup, so
    // the note about the fix database would describe something that is not
    // happening.
    if (!gameName.trimmed().isEmpty()) {
        layout->addWidget(UiHelp::helpLabel(
            Vanta::tr("The umu fix database lists workarounds umu applies while the game starts. "
                      "An entry is not a promise that the game will work."),
            this));
    }

    bodyLayout()->addLayout(layout);
    bodyLayout()->addStretch(1);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_declineButton = new QPushButton(Vanta::tr("Not now"), this);
    m_declineButton->setCursor(Qt::PointingHandCursor);
    m_declineButton->setAutoDefault(false);
    connect(m_declineButton, &QPushButton::clicked, this, [this] {
        // Cancelling an install should leave the offer open so the user can
        // start it again; only "Not now" declines the offer.
        if (m_installer->busy()) {
            m_installer->cancel();
            setStatus(Vanta::tr("The install was cancelled."));
            return;
        }
        reject();
    });
    buttons->addWidget(m_declineButton);

    m_installButton = new QPushButton(Vanta::tr("Install umu-launcher"), this);
    m_installButton->setCursor(Qt::PointingHandCursor);
    m_installButton->setDefault(true);
    UiHelp::makePrimary(m_installButton);
    connect(m_installButton, &QPushButton::clicked, this, [this] {
        // The lookup answer cannot change what the install does, so a slow
        // check must not hold the button hostage.
        m_lookup->disconnect(this);
        m_installer->install();
    });
    buttons->addWidget(m_installButton);
    bodyLayout()->addLayout(buttons);
}

void UmuInstallDialog::reject()
{
    m_installer->cancel();
    VantaDialog::reject();
}

void UmuInstallDialog::setBusy(bool busy)
{
    m_installButton->setEnabled(!busy);
    m_declineButton->setText(busy ? Vanta::tr("Cancel install") : Vanta::tr("Not now"));
    m_progress->setVisible(busy);
    if (!busy) {
        m_installButton->setText(Vanta::tr("Install umu-launcher"));
        m_installButton->setEnabled(true);
    }
}

void UmuInstallDialog::setStatus(const QString &text, const QString &kind)
{
    // Settings hides the line before an install because there is no lookup
    // there, so progress and errors have to bring it back.
    m_statusLabel->setVisible(true);
    m_statusLabel->setText(text);
    m_statusLabel->setProperty("class", kind.isEmpty() ? QStringLiteral("muted") : kind);
    m_statusLabel->style()->unpolish(m_statusLabel);
    m_statusLabel->style()->polish(m_statusLabel);
}

void UmuInstallDialog::onLookupFinished(const QString &appId, bool found, const QString &error)
{
    Q_UNUSED(appId)
    if (found) {
        setStatus(Vanta::tr("This game has an entry in the umu fix database."));
    } else if (!error.isEmpty()) {
        setStatus(Vanta::tr("The umu fix database could not be checked, so no fix entry was confirmed for this game."));
    } else {
        setStatus(Vanta::tr("No fix entry was confirmed for this game, so umu-launcher may not change how it runs."));
    }
}

void UmuInstallDialog::showCompleted(const QString &message)
{
    m_installed = true;
    setStatus(message);
    accept();
}

void UmuInstallDialog::showFailure(const QString &message)
{
    setBusy(false);
    setStatus(message, QStringLiteral("warning"));
    m_installButton->setText(Vanta::tr("Try again"));
}

bool UmuInstallDialog::offer(const QString &gameName, const QString &appId, ThemeManager *theme, QWidget *parent)
{
    UmuInstallDialog dialog(gameName, appId, theme, parent);
    dialog.exec();
    return dialog.installed();
}
