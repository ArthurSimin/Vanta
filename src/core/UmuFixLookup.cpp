#include "UmuFixLookup.h"

#include "I18n.h"
#include "UmuLauncher.h"
#include "Version.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>

UmuFixLookup::UmuFixLookup(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

void UmuFixLookup::check(const QString &appId)
{
    if (m_reply) {
        // abort() still emits finished, which would deliver a second answer
        // for the previous request.
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }

    const QString trimmed = UmuLauncher::normalizeAppId(appId);
    static const QRegularExpression digits(QStringLiteral("^\\d+$"));
    if (!digits.match(trimmed).hasMatch()) {
        // A slug or an empty id cannot name a file in the index, so say the
        // check did not happen instead of inventing "no entry".
        finish(appId, false,
               Vanta::tr("The game has no numeric Steam app id, so the umu fix index cannot be checked."));
        return;
    }

    QNetworkRequest request(
        QUrl(QStringLiteral("https://raw.githubusercontent.com/Open-Wine-Components/umu-protonfixes/"
                            "master/gamefixes-steam/%1.py")
                 .arg(trimmed)));
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Vanta/%1").arg(QStringLiteral(VANTA_VERSION)));
    request.setTransferTimeout(20000);

    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, appId] {
        reply->deleteLater();
        if (m_reply == reply)
            m_reply = nullptr;

        const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        if (!status.isValid()) {
            finish(appId, false, Vanta::tr("The umu fix index could not be reached."));
            return;
        }
        const int code = status.toInt();
        if (code == 200) {
            finish(appId, true, QString());
            return;
        }
        if (code == 404) {
            finish(appId, false, QString());
            return;
        }
        finish(appId, false, Vanta::tr("The umu fix index answered with HTTP status %1.").arg(code));
    });
}

void UmuFixLookup::finish(const QString &appId, bool found, const QString &error)
{
    emit finished(appId, found, error);
}