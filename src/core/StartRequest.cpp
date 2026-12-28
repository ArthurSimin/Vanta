#include "StartRequest.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QUrl>

StartRequest StartRequest::fromArguments(const QStringList &arguments)
{
    const QString launchOption = QStringLiteral("--launch");
    StartRequest request;
    bool optionsEnded = false;
    for (int index = 0; index < arguments.size(); ++index) {
        const QString &argument = arguments.at(index);
        if (argument.isEmpty())
            continue;
        if (!optionsEnded && argument.startsWith(QLatin1Char('-'))) {
            if (argument == QStringLiteral("--"))
                optionsEnded = true;
            else if (argument == QStringLiteral("--big-picture"))
                request.bigPicture = true;
            else if (argument == launchOption && index + 1 < arguments.size())
                request.launchGameId = arguments.at(++index);
            else if (argument.startsWith(launchOption + QLatin1Char('=')))
                request.launchGameId = argument.mid(launchOption.size() + 1);
            continue;
        }
        const QUrl url(argument);
        const QString path = url.isLocalFile() ? url.toLocalFile() : argument;
        const QString absolute = QFileInfo(path).absoluteFilePath();
        if (!request.files.contains(absolute))
            request.files.append(absolute);
    }
    return request;
}

QJsonObject StartRequest::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("files"), QJsonArray::fromStringList(files));
    object.insert(QStringLiteral("launch"), launchGameId);
    object.insert(QStringLiteral("bigPicture"), bigPicture);
    object.insert(QStringLiteral("activationToken"), activationToken);
    return object;
}

StartRequest StartRequest::fromJson(const QJsonObject &object)
{
    StartRequest request;
    const QJsonArray entries = object.value(QStringLiteral("files")).toArray();
    for (const QJsonValue &entry : entries) {
        if (entry.isString())
            request.files.append(entry.toString());
    }
    request.launchGameId = object.value(QStringLiteral("launch")).toString();
    request.bigPicture = object.value(QStringLiteral("bigPicture")).toBool();
    request.activationToken = object.value(QStringLiteral("activationToken")).toString();
    return request;
}
