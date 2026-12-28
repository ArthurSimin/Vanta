#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

// What one start of Vanta asks for. It is read from the command line and either
// handled by this process or handed to the one that is already running.
struct StartRequest
{
    // Executables to add, as absolute paths.
    QStringList files;
    // Library id from --launch, which desktop shortcuts use.
    QString launchGameId;
    // --big-picture, for starting straight into the television view.
    bool bigPicture = false;
    // Lets the running window take focus on Wayland.
    QString activationToken;

    // Relative paths are resolved here, because the process that ends up
    // handling the request has a different working directory.
    static StartRequest fromArguments(const QStringList &arguments);

    QJsonObject toJson() const;
    static StartRequest fromJson(const QJsonObject &object);
};
