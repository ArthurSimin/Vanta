#include "I18n.h"
#include "MainWindow.h"
#include "SingleInstance.h"
#include "Storage.h"
#include "Version.h"

#include <QApplication>
#include <QIcon>
#include <QLocale>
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
    const QStringList files = SingleInstance::filesFromArguments(QApplication::arguments().mid(1));

    Storage storage;
    SingleInstance instance(storage.settingsPath());
    if (!instance.claim()) {
        if (instance.forward(files, qEnvironmentVariable("XDG_ACTIVATION_TOKEN")))
            return 0;
        // Nobody answered: the other process was quitting or is stuck. Take over
        // if it is gone by now, and start either way so the user gets a window.
        instance.claim();
    }

    // The catalog is installed before the first window exists, so the first
    // paint is already translated. Storage reads settings.json without needing
    // the library, so a saved language is known this early.
    QStringList loadWarnings;
    I18n::install(storage.loadSettings(&loadWarnings).language);

    MainWindow window(loadWarnings);
    window.show();
    QObject::connect(&instance, &SingleInstance::activated, &window, &MainWindow::openFromAnotherStart);
    if (!files.isEmpty())
        QTimer::singleShot(0, &window, [&window, files] { window.quickAddFiles(files); });
    return app.exec();
}
