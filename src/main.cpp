#include "I18n.h"
#include "MainWindow.h"
#include "SingleInstance.h"
#include "StartRequest.h"
#include "Storage.h"
#include "Version.h"

#include <QApplication>
#include <QIcon>
#include <QLocale>
#include <QMessageBox>
#include <QTimer>

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--version") || arg == QStringLiteral("-v")) {
            fprintf(stdout, "Vanta %s\n", VANTA_VERSION);
            return 0;
        }
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Vanta"));
    QApplication::setApplicationDisplayName(QStringLiteral("Vanta"));
    QApplication::setApplicationVersion(QStringLiteral(VANTA_VERSION));
    QApplication::setOrganizationName(QStringLiteral("Vanta"));
    QApplication::setOrganizationDomain(QStringLiteral("github.com"));
    QApplication::setDesktopFileName(QStringLiteral(VANTA_APP_ID));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/vanta.svg")));

    QLocale::setDefault(QLocale::system());

    // Qt has removed its own options from arguments() by now, so what is left is
    // the program name and whatever a file manager passed along.
    StartRequest request = StartRequest::fromArguments(QApplication::arguments().mid(1));
    request.activationToken = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");

    Storage storage;
    SingleInstance instance(storage.settingsPath());
    while (!instance.claim()) {
        if (instance.forward(request))
            return 0;
        // The other process was quitting, or it is stuck. A second window would
        // overwrite what the first one saves, so there is none until it is gone.
        if (instance.claim())
            break;
        QStringList ignored;
        I18n::install(storage.loadSettings(&ignored).language);
        const auto reply = QMessageBox::warning(
            nullptr, QStringLiteral("Vanta"),
            Vanta::tr("Vanta is already open but does not respond. Close it, then try again."),
            QMessageBox::Retry | QMessageBox::Cancel, QMessageBox::Retry);
        if (reply != QMessageBox::Retry)
            return 1;
    }

    // The catalog is installed before the first window exists, so the first
    // paint is already translated. Storage reads settings.json without needing
    // the library, so a saved language is known this early.
    QStringList loadWarnings;
    I18n::install(storage.loadSettings(&loadWarnings).language);

    MainWindow window(loadWarnings);
    window.show();
    QObject::connect(&instance, &SingleInstance::activated, &window, &MainWindow::openFromAnotherStart);
    QTimer::singleShot(0, &window, [&window, request] { window.handleStartRequest(request); });
    return app.exec();
}
