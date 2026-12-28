#include "CoverFetcher.h"
#include "I18n.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>

namespace {
// SteamGridDB issues one key per account. This is the key Vanta ships with so the
// feature works out of the box; Settings lets anyone override it with their own.
const char kBuiltInApiKey[] = "4bbdc63e99f0af9a46af980f7d05dac7";

QString normalise(const QString &value)
{
    QString result = value.toLower();
    result.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral(" "));
    return result.simplified();
}

QStringList wordsOf(const QString &value)
{
    const QStringList words = value.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    // Articles carry no identifying information, and keeping them would let
    // "The Witcher 3" look more like "The Witcher 2" than it really is.
    static const QStringList stopWords = {QStringLiteral("the"), QStringLiteral("a"),
                                          QStringLiteral("an"), QStringLiteral("of")};
    QStringList filtered;
    for (const QString &word : words) {
        if (!stopWords.contains(word))
            filtered.append(word);
    }
    return filtered.isEmpty() ? words : filtered;
}

bool isNumberWord(const QString &word)
{
    if (word.isEmpty())
        return false;
    for (const QChar &character : word) {
        if (!character.isDigit())
            return false;
    }
    return true;
}

int editDistance(const QString &a, const QString &b)
{
    const int aLength = a.size();
    const int bLength = b.size();
    if (aLength == 0)
        return bLength;
    if (bLength == 0)
        return aLength;

    QList<int> previous;
    QList<int> current;
    previous.resize(bLength + 1);
    current.resize(bLength + 1);
    for (int j = 0; j <= bLength; ++j)
        previous[j] = j;

    for (int i = 1; i <= aLength; ++i) {
        current[0] = i;
        for (int j = 1; j <= bLength; ++j) {
            const int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            current[j] = qMin(qMin(current[j - 1] + 1, previous[j] + 1), previous[j - 1] + cost);
        }
        previous = current;
    }
    return previous.at(bLength);
}

// Similarity of two individual words, 0..1. Numbers are compared strictly so that
// "Witcher 3" can never drift towards "Witcher 2".
qreal wordSimilarity(const QString &a, const QString &b)
{
    if (a == b)
        return 1.0;
    if (isNumberWord(a) || isNumberWord(b))
        return 0.0;
    const int longest = qMax(a.size(), b.size());
    if (longest == 0)
        return 0.0;
    const qreal distance = editDistance(a, b);
    return qBound(0.0, 1.0 - distance / longest, 1.0);
}

QStringList numberWords(const QStringList &words)
{
    QStringList numbers;
    for (const QString &word : words) {
        if (isNumberWord(word))
            numbers.append(word);
    }
    return numbers;
}

// Words that describe a re-release of the same game rather than a different
// title. Anything else the query does not carry is a distinguishing word.
bool isReleaseQualifier(const QString &word)
{
    static const QStringList qualifiers = {
        QStringLiteral("game"), QStringLiteral("edition"), QStringLiteral("goty"),
        QStringLiteral("definitive"), QStringLiteral("remastered"), QStringLiteral("complete"),
        QStringLiteral("deluxe"), QStringLiteral("ultimate"), QStringLiteral("enhanced"),
        QStringLiteral("special"), QStringLiteral("anniversary"), QStringLiteral("year"),
        QStringLiteral("classic"), QStringLiteral("hd")};
    return qualifiers.contains(word);
}

// Decides whether a Steam search result names the same release as the library
// entry. Similarity ranks options well, but it is too permissive to decide
// this on its own: "Dawn of War II" keeps every word of "Dawn of War", and
// "Neon Geometry Dash" keeps every word of "Geometry Dash", while both still
// score highly. Automatic fetching therefore requires the two titles to name
// the same words, allowing only re-release qualifiers on the candidate side.
bool sameSteamRelease(const QString &query, const QString &candidate)
{
    const QStringList queryWords = wordsOf(normalise(query));
    const QStringList candidateWords = wordsOf(normalise(candidate));
    if (queryWords.isEmpty() || candidateWords.isEmpty())
        return false;

    // Every word the candidate adds must describe a re-release. This is what
    // keeps a sequel or a spin-off from taking the original's place.
    for (const QString &word : candidateWords) {
        if (isReleaseQualifier(word))
            continue;
        qreal best = 0.0;
        for (const QString &queryWord : queryWords)
            best = qMax(best, wordSimilarity(word, queryWord));
        if (best < 0.82)
            return false;
    }

    // The candidate must still carry every meaningful word of the query, so a
    // shorter prequel never stands in for a numbered entry. One typo is
    // tolerated, so a misspelt library name still matches its store entry.
    for (const QString &word : queryWords) {
        if (isReleaseQualifier(word))
            continue;
        qreal best = 0.0;
        for (const QString &candidateWord : candidateWords)
            best = qMax(best, wordSimilarity(word, candidateWord));
        if (best < 0.82)
            return false;
    }
    return true;
}

// Network errors stringify as the full request URL, which is useless in a dialog.
// Report the meaningful cause instead.
QString describeFailure(int status, const QString &fallback)
{
    switch (status) {
    case 401:
    case 403:
        return Vanta::tr("SteamGridDB rejected the API key.");
    case 404:
        return Vanta::tr("SteamGridDB has no entry for this game.");
    case 429:
        return Vanta::tr("SteamGridDB is rate limiting this API key. Try again in a minute.");
    case 500:
    case 502:
    case 503:
    case 504:
        return Vanta::tr("SteamGridDB is having server trouble. Try again later.");
    default:
        break;
    }
    if (status > 0)
        return Vanta::tr("%1 (HTTP %2).").arg(fallback).arg(status);
    return Vanta::tr("%1. Check your internet connection.").arg(fallback);
}

bool looksLikeImage(const QByteArray &payload)
{
    return payload.startsWith("\x89PNG\r\n\x1a\n")
        || payload.startsWith("\xff\xd8\xff")
        || payload.startsWith("GIF8")
        || (payload.startsWith("RIFF") && payload.mid(8, 4) == QByteArray("WEBP"));
}

// Steam's search endpoint lists apps, packages and bundles, and only an app has
// the library artwork a cover lookup is after. Of the apps that name the same
// release, the best-scoring one is returned, or 0 when none qualifies.
int bestSteamAppId(const QString &gameName, const QByteArray &payload)
{
    const QJsonArray items = QJsonDocument::fromJson(payload).object()
                                 .value(QStringLiteral("items")).toArray();
    int appId = 0;
    int bestScore = 0;
    for (const QJsonValue &value : items) {
        const QJsonObject entry = value.toObject();
        if (entry.value(QStringLiteral("type")).toString() != QStringLiteral("app"))
            continue;
        const int id = entry.value(QStringLiteral("id")).toInt();
        const QString name = entry.value(QStringLiteral("name")).toString();
        if (id <= 0 || name.isEmpty())
            continue;
        // A sequel or a spin-off can outrank the original on similarity alone,
        // so it is skipped rather than allowed to block a later valid result.
        if (!sameSteamRelease(gameName, name))
            continue;
        // Equal scores keep the earlier result, which is Steam's own relevance
        // order.
        const int score = CoverFetcher::similarity(gameName, name);
        if (score > bestScore) {
            bestScore = score;
            appId = id;
        }
    }
    return appId;
}

// Resolves the portrait library art from Steam's store-browse response. The old
// /steam/apps/<id>/library_600x900.jpg path is not served for newer releases:
// their assets live under a content hash, and the response reports both the
// hash and the file name, which differs between older and newer apps.
QString steamLibraryArtUrl(const QByteArray &payload)
{
    const QJsonArray items = QJsonDocument::fromJson(payload).object()
                                 .value(QStringLiteral("response")).toObject()
                                 .value(QStringLiteral("store_items")).toArray();
    if (items.isEmpty())
        return QString();
    const QJsonObject assets = items.first().toObject()
                                   .value(QStringLiteral("assets")).toObject();
    const QString format = assets.value(QStringLiteral("asset_url_format")).toString();
    // Prefer the 2x portrait art (600x900); older apps may only declare the 1x
    // name.
    QString file = assets.value(QStringLiteral("library_capsule_2x")).toString();
    if (file.isEmpty())
        file = assets.value(QStringLiteral("library_capsule")).toString();
    if (format.isEmpty() || file.isEmpty())
        return QString();
    QString path = format;
    path.replace(QStringLiteral("${FILENAME}"), file);
    return QStringLiteral("https://shared.akamai.steamstatic.com/store_item_assets/") + path;
}

// The guess kept for a store-browse failure. It still resolves for older
// releases, which is why it stays as a fallback rather than the primary source.
QString legacySteamLibraryArtUrl(int appId)
{
    return QStringLiteral("https://steamcdn-a.akamaihd.net/steam/apps/%1/library_600x900.jpg")
        .arg(appId);
}
}

CoverFetcher::CoverFetcher(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_apiKey(QString::fromLatin1(kBuiltInApiKey))
{
}

CoverFetcher::~CoverFetcher()
{
    cancel();
}

QString CoverFetcher::defaultApiKey()
{
    return QString::fromLatin1(kBuiltInApiKey);
}

QString CoverFetcher::coversDirectory()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString path = QDir(base).filePath(QStringLiteral("vanta/covers"));
    QDir().mkpath(path);
    return path;
}

QString CoverFetcher::suggestedCoverPath(const QString &gameId, const QString &extension)
{
    QString suffix = extension.trimmed().toLower();
    if (!suffix.startsWith(QLatin1Char('.')))
        suffix.prepend(QLatin1Char('.'));
    if (suffix.size() < 2 || suffix.size() > 5)
        suffix = QStringLiteral(".jpg");
    return QDir(coversDirectory()).filePath(sanitizeFileName(gameId) + suffix);
}

QString CoverFetcher::detectImageExtension(const QByteArray &payload)
{
    if (payload.startsWith("\x89PNG\r\n\x1a\n"))
        return QStringLiteral(".png");
    if (payload.startsWith("\xff\xd8\xff"))
        return QStringLiteral(".jpg");
    if (payload.startsWith("GIF8"))
        return QStringLiteral(".gif");
    if (payload.startsWith("RIFF") && payload.mid(8, 4) == QByteArray("WEBP"))
        return QStringLiteral(".webp");
    return QStringLiteral(".jpg");
}

QString CoverFetcher::sanitizeFileName(const QString &value)
{
    QString result = value;
    result.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
    if (result.isEmpty())
        result = QStringLiteral("cover");
    return result;
}

int CoverFetcher::similarity(const QString &query, const QString &candidate)
{
    const QString a = normalise(query);
    const QString b = normalise(candidate);
    if (a.isEmpty() || b.isEmpty())
        return 0;
    if (a == b)
        return 100;

    const QStringList aWords = wordsOf(a);
    const QStringList bWords = wordsOf(b);
    if (aWords.isEmpty() || bWords.isEmpty())
        return 0;

    // Align each query word with its best counterpart in the candidate. Averaging
    // keeps "Skyrim" close to the full title "The Elder Scrolls V: Skyrim".
    qreal queryCoverage = 0.0;
    for (const QString &word : aWords) {
        qreal best = 0.0;
        for (const QString &other : bWords)
            best = qMax(best, wordSimilarity(word, other));
        queryCoverage += best;
    }
    queryCoverage /= aWords.size();

    qreal score = queryCoverage * 100.0;

    // Words the query does not account for make a candidate less likely, but the
    // penalty must not depend on how much the leftover word happens to look like
    // the query: otherwise "Tetris Attack" would beat "Tetris Ultimate" for the
    // typo "Testris" just because "attack" is textually nearer to it.
    int unmatched = 0;
    for (const QString &other : bWords) {
        qreal best = 0.0;
        for (const QString &word : aWords)
            best = qMax(best, wordSimilarity(word, other));
        if (best < 0.72)
            ++unmatched;
    }
    if (unmatched > 0)
        score *= 1.0 - 0.16 * (static_cast<qreal>(unmatched) / bWords.size());

    // Sequel numbers are decisive. "The Witcher 3" must never resolve to
    // "The Witcher 2", and a numbered title should not win for a bare query.
    const QStringList queryNumbers = numberWords(aWords);
    const QStringList candidateNumbers = numberWords(bWords);
    if (!queryNumbers.isEmpty()) {
        bool allPresent = true;
        for (const QString &number : queryNumbers) {
            if (!candidateNumbers.contains(number)) {
                allPresent = false;
                break;
            }
        }
        if (!allPresent)
            score *= 0.55;
    } else if (!candidateNumbers.isEmpty()) {
        score *= 0.92;
    }

    return qBound(0, qRound(score), 100);
}

void CoverFetcher::setApiKey(const QString &apiKey)
{
    const QString trimmed = apiKey.trimmed();
    m_apiKey = trimmed.isEmpty() ? defaultApiKey() : trimmed;
}

bool CoverFetcher::hasApiKey() const
{
    return !m_apiKey.isEmpty();
}

QNetworkRequest CoverFetcher::makeRequest(const QUrl &url) const
{
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("Bearer ") + m_apiKey.toUtf8());
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Vanta/1.0"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    // Without a limit one stalled lookup blocks every cover queued behind it.
    request.setTransferTimeout(20000);
    return request;
}

QNetworkRequest CoverFetcher::makePublicRequest(const QUrl &url) const
{
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "application/json,image/*");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Vanta/1.0"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    // Qt 6.2 leaves the transfer timeout disabled, so a Steam connection that
    // stalls after opening would block the picker without ever reaching the
    // SteamGridDB fallback.
    request.setTransferTimeout(20000);
    return request;
}

void CoverFetcher::cleanupReply()
{
    if (!m_reply)
        return;
    m_reply->disconnect(this);
    m_reply->deleteLater();
    m_reply = nullptr;
}

void CoverFetcher::cleanupThumbReplies()
{
    for (QNetworkReply *reply : m_thumbReplies) {
        reply->disconnect(this);
        reply->deleteLater();
    }
    m_thumbReplies.clear();
}

void CoverFetcher::cancel()
{
    m_fetchQueue.clear();
    cleanupReply();
    cleanupThumbReplies();
    m_pendingGameId.clear();
    m_pendingGameName.clear();
    m_steamArt = CoverArt();
}

void CoverFetcher::fetchCover(const QString &gameId, const QString &gameName)
{
    if (gameId.isEmpty() || gameName.trimmed().isEmpty())
        return;
    if (m_reply) {
        for (const auto &item : m_fetchQueue) {
            if (item.first == gameId)
                return;
        }
        if (m_pendingGameId != gameId) {
            m_fetchQueue.append(qMakePair(gameId, gameName.trimmed()));
        }
        return;
    }

    m_mode = Mode::SaveFirst;
    m_pendingGameId = gameId;
    m_pendingGameName = gameName.trimmed();
    emit started(gameId);
    // Steam's own art needs no API key, so it is tried before the key check that
    // only the SteamGridDB fallback depends on.
    searchSteam(gameId, m_pendingGameName);
}

void CoverFetcher::listCoverArt(const QString &gameId, const QString &gameName)
{
    if (gameId.isEmpty() || gameName.trimmed().isEmpty())
        return;
    requeueActiveFetch(gameId);
    m_mode = Mode::ListArtworks;
    m_steamArt = CoverArt();
    if (m_reply) {
        cleanupReply();
    }
    m_pendingGameId = gameId;
    m_pendingGameName = gameName.trimmed();
    emit started(gameId);
    // Steam's library art needs no key, so the store is asked first and its
    // cover, when there is one, is offered alongside the SteamGridDB grids.
    searchSteam(gameId, m_pendingGameName);
}

void CoverFetcher::downloadCoverArt(const QString &gameId, const CoverArt &art)
{
    if (gameId.isEmpty() || art.fullUrl.isEmpty())
        return;
    requeueActiveFetch(gameId);
    // An automatic lookup for this game would replace the art just chosen.
    for (int index = m_fetchQueue.size() - 1; index >= 0; --index) {
        if (m_fetchQueue.at(index).first == gameId)
            m_fetchQueue.removeAt(index);
    }
    m_mode = Mode::SaveFirst;
    if (m_reply) {
        cleanupReply();
    }
    m_pendingGameId = gameId;
    // Empty marks a download the user picked, which must never be repeated as
    // an automatic lookup.
    m_pendingGameName.clear();
    emit started(gameId);
    downloadImage(gameId, art.fullUrl);
}

void CoverFetcher::requeueActiveFetch(const QString &interruptingGameId)
{
    if (!m_reply || m_mode != Mode::SaveFirst || m_pendingGameName.isEmpty()
        || m_pendingGameId == interruptingGameId) {
        return;
    }
    m_fetchQueue.prepend(qMakePair(m_pendingGameId, m_pendingGameName));
}

void CoverFetcher::resumeQueue()
{
    if (m_reply)
        return;
    queueNextFetch();
}

void CoverFetcher::queueNextFetch()
{
    m_pendingGameId.clear();
    m_pendingGameName.clear();
    if (m_fetchQueue.isEmpty())
        return;

    const auto next = m_fetchQueue.takeFirst();
    QTimer::singleShot(150, this, [this, next]() {
        if (!m_reply) {
            fetchCover(next.first, next.second);
        } else {
            m_fetchQueue.prepend(next);
        }
    });
}

void CoverFetcher::emitFailed(const QString &gameId, const QString &message)
{
    emit failed(gameId, message);
    // Both modes continue the queue: an artwork listing that failed before the
    // picker opened would otherwise strand every cover still waiting.
    queueNextFetch();
}

void CoverFetcher::emitFinished(const QString &gameId, const QString &coverPath)
{
    emit finished(gameId, coverPath);
    if (m_mode == Mode::SaveFirst) {
        queueNextFetch();
    }
}

void CoverFetcher::searchSteam(const QString &gameId, const QString &gameName)
{
    QUrl url(QStringLiteral("https://store.steampowered.com/api/storesearch/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("term"), gameName);
    query.addQueryItem(QStringLiteral("l"), QStringLiteral("english"));
    query.addQueryItem(QStringLiteral("cc"), QStringLiteral("US"));
    url.setQuery(query);

    m_reply = m_network->get(makePublicRequest(url));
    connect(m_reply, &QNetworkReply::finished, this, [this, gameId, gameName] {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        cleanupReply();

        // A failed search is not reported on its own: Steam is the preferred
        // source, not a requirement, and SteamGridDB still gets a chance.
        int appId = 0;
        if (error == QNetworkReply::NoError)
            appId = bestSteamAppId(gameName, payload);

        if (appId <= 0) {
            advanceWithoutSteam(gameId, gameName);
            return;
        }

        resolveSteamArt(gameId, gameName, appId);
    });
}

// Asks the store-browse API for the app's current asset paths. The artwork URL
// cannot be guessed any more: newer releases serve it from a hashed path, and
// the legacy library_600x900.jpg path answers 404.
void CoverFetcher::resolveSteamArt(const QString &gameId, const QString &gameName, int appId)
{
    QUrl url(QStringLiteral("https://api.steampowered.com/IStoreBrowseService/GetItems/v1/"));
    const QString input = QStringLiteral(
        "{\"ids\":[{\"appid\":%1}],\"context\":{\"language\":\"english\","
        "\"country_code\":\"US\",\"steam_realm\":1},"
        "\"data_request\":{\"include_assets\":true}}")
        .arg(appId);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("input_json"), input);
    url.setQuery(query);

    m_reply = m_network->get(makePublicRequest(url));
    connect(m_reply, &QNetworkReply::finished, this, [this, gameId, gameName, appId] {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        cleanupReply();

        QString coverUrl;
        if (error == QNetworkReply::NoError)
            coverUrl = steamLibraryArtUrl(payload);
        // The legacy path still resolves for older releases, so it covers a
        // store-browse failure without blocking the SteamGridDB fallback.
        if (coverUrl.isEmpty())
            coverUrl = legacySteamLibraryArtUrl(appId);

        if (m_mode == Mode::ListArtworks) {
            // Confirm the art exists before offering it in the picker, then
            // list the SteamGridDB options beside it.
            fetchSteamArtCandidate(gameId, gameName, appId, coverUrl);
            return;
        }
        downloadImage(gameId, coverUrl, true);
    });
}

// Steam produced no usable cover. Automatic fetching still falls back to
// SteamGridDB; the picker lists SteamGridDB grids and, when no key is usable,
// keeps whatever a previous stage already holds rather than failing outright.
void CoverFetcher::advanceWithoutSteam(const QString &gameId, const QString &gameName)
{
    if (m_mode == Mode::ListArtworks) {
        continueListingGrids(gameId, gameName);
        return;
    }
    searchGridsFallback(gameId, gameName);
}

void CoverFetcher::searchGridsFallback(const QString &gameId, const QString &gameName)
{
    if (!hasApiKey()) {
        emitFailed(gameId, Vanta::tr("No SteamGridDB API key is configured."));
        return;
    }
    searchByName(gameId, gameName);
}

// The picker's Steam option: verify the library art actually exists, because
// Steam answers 404 for a release that has none, then move on to the grids.
void CoverFetcher::fetchSteamArtCandidate(const QString &gameId, const QString &gameName,
                                          int appId, const QString &coverUrl)
{
    m_reply = m_network->get(makePublicRequest(QUrl(coverUrl)));
    connect(m_reply, &QNetworkReply::finished, this, [this, gameId, gameName, appId, coverUrl] {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        cleanupReply();

        // A missing image is a normal miss, not a failure: the picker simply
        // opens without a Steam entry.
        if (error == QNetworkReply::NoError && looksLikeImage(payload)) {
            m_steamArt = CoverArt();
            m_steamArt.gridId = QStringLiteral("steam-") + QString::number(appId);
            m_steamArt.fullUrl = coverUrl;
            m_steamArt.thumbUrl = coverUrl;
            // The store is the source, not an artist; label it as such.
            m_steamArt.author = QStringLiteral("Steam");
        }
        continueListingGrids(gameId, gameName);
    });
}

void CoverFetcher::continueListingGrids(const QString &gameId, const QString &gameName)
{
    if (!hasApiKey()) {
        // Without a key SteamGridDB cannot contribute, but a Steam cover may
        // already be in hand and offering it beats failing the picker.
        if (offerSteamArtOnly(gameId, gameName))
            return;
        emitFailed(gameId, Vanta::tr("No SteamGridDB API key is configured."));
        return;
    }
    searchByName(gameId, gameName);
}

// True when the picker can still be opened with the Steam cover alone. Used on
// every SteamGridDB failure path so a store match is never discarded.
bool CoverFetcher::offerSteamArtOnly(const QString &gameId, const QString &matchedName)
{
    if (m_mode != Mode::ListArtworks || m_steamArt.fullUrl.isEmpty())
        return false;
    emit artworksListed(gameId, matchedName, {m_steamArt});
    return true;
}

void CoverFetcher::searchByName(const QString &gameId, const QString &gameName)
{
    QUrl url(QStringLiteral("https://www.steamgriddb.com/api/v2/search/autocomplete/")
             + QString::fromLatin1(QUrl::toPercentEncoding(gameName)));
    m_reply = m_network->get(makeRequest(url));
    connect(m_reply, &QNetworkReply::finished, this, [this, gameId, gameName] {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        cleanupReply();

        if (error != QNetworkReply::NoError) {
            if (offerSteamArtOnly(gameId, gameName))
                return;
            emitFailed(gameId, describeFailure(
                status, Vanta::tr("SteamGridDB could not be searched")));
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(payload).object();
        if (!root.value(QStringLiteral("success")).toBool()) {
            if (offerSteamArtOnly(gameId, gameName))
                return;
            emitFailed(gameId, Vanta::tr("SteamGridDB returned no results for “%1”.").arg(gameName));
            return;
        }

        const QJsonArray data = root.value(QStringLiteral("data")).toArray();
        CoverCandidate best;
        for (const QJsonValue &value : data) {
            const QJsonObject entry = value.toObject();
            const QString id = QString::number(entry.value(QStringLiteral("id")).toInt());
            const QString name = entry.value(QStringLiteral("name")).toString();
            if (id.isEmpty() || name.isEmpty())
                continue;
            const int score = similarity(gameName, name);
            if (score > best.score) {
                best.gameId = id;
                best.gameName = name;
                best.score = score;
            }
        }

        if (best.gameId.isEmpty() || best.score < 45) {
            if (offerSteamArtOnly(gameId, gameName))
                return;
            emitFailed(gameId, Vanta::tr("No SteamGridDB match was close enough to “%1”.").arg(gameName));
            return;
        }

        emit resolved(gameId, best.gameName, best.score);
        requestGrids(gameId, best.gameId, best.gameName);
    });
}

void CoverFetcher::requestGrids(const QString &gameId, const QString &steamGridId,
                                const QString &matchedName)
{
    QUrl url(QStringLiteral("https://www.steamgriddb.com/api/v2/grids/game/") + steamGridId);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("dimensions"), QStringLiteral("600x900,342x482,660x930"));
    query.addQueryItem(QStringLiteral("types"), QStringLiteral("static"));
    query.addQueryItem(QStringLiteral("nsfw"), QStringLiteral("false"));
    query.addQueryItem(QStringLiteral("humor"), QStringLiteral("false"));
    query.addQueryItem(QStringLiteral("epilepsy"), QStringLiteral("false"));
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("30"));
    url.setQuery(query);

    const Mode mode = m_mode;
    m_reply = m_network->get(makeRequest(url));
    connect(m_reply, &QNetworkReply::finished, this, [this, gameId, matchedName, mode] {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        cleanupReply();

        if (error != QNetworkReply::NoError) {
            if (offerSteamArtOnly(gameId, matchedName))
                return;
            emitFailed(gameId, describeFailure(
                status, Vanta::tr("SteamGridDB has no grid list for the matched game")));
            return;
        }

        const QJsonObject root = QJsonDocument::fromJson(payload).object();
        const QJsonArray data = root.value(QStringLiteral("data")).toArray();

        QList<CoverArt> artworks;
        for (const QJsonValue &value : data) {
            const QJsonObject entry = value.toObject();
            CoverArt art;
            art.fullUrl = entry.value(QStringLiteral("url")).toString();
            art.thumbUrl = entry.value(QStringLiteral("thumb")).toString();
            art.gridId = QString::number(entry.value(QStringLiteral("id")).toInt());
            art.width = entry.value(QStringLiteral("width")).toInt();
            art.height = entry.value(QStringLiteral("height")).toInt();
            art.upvotes = entry.value(QStringLiteral("upvotes")).toInt();
            art.author = entry.value(QStringLiteral("author")).toObject()
                             .value(QStringLiteral("name")).toString();
            if (art.fullUrl.isEmpty())
                continue;
            artworks.append(art);
        }

        if (artworks.isEmpty()) {
            if (offerSteamArtOnly(gameId, matchedName))
                return;
            emitFailed(gameId, Vanta::tr("SteamGridDB has no portrait grid for this game yet."));
            return;
        }

        if (mode == Mode::ListArtworks) {
            // The Steam cover, when there is one, leads the choices so the
            // picker opens on the same art automatic fetching would use.
            if (!m_steamArt.fullUrl.isEmpty())
                artworks.prepend(m_steamArt);
            emit artworksListed(gameId, matchedName, artworks);
            return;
        }

        downloadImage(gameId, artworks.first().fullUrl);
    });
}

void CoverFetcher::downloadThumbnail(const QString &gridId, const QString &thumbUrl)
{
    if (gridId.isEmpty() || thumbUrl.isEmpty())
        return;
    QNetworkRequest request{QUrl(thumbUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Vanta/1.0"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    request.setTransferTimeout(20000);

    // Thumbnails are fetched concurrently: the picker asks for every artwork at
    // once, so serialising or cancelling previous requests would starve the grid.
    auto *reply = m_network->get(request);
    m_thumbReplies.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gridId] {
        m_thumbReplies.removeAll(reply);
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        reply->deleteLater();
        if (error != QNetworkReply::NoError || payload.isEmpty())
            return;
        emit thumbnailReady(gridId, payload);
    });
}

void CoverFetcher::downloadImage(const QString &gameId, const QString &imageUrl, bool fallBackToGrids)
{
    QNetworkRequest request{QUrl(imageUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Vanta/1.0"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    // A stalled image download would otherwise hold the fetch queue open. The
    // caller's error path already falls back to SteamGridDB or reports a miss.
    request.setTransferTimeout(20000);

    m_reply = m_network->get(request);
    connect(m_reply, &QNetworkReply::finished, this, [this, gameId, fallBackToGrids] {
        QNetworkReply *reply = m_reply;
        if (!reply)
            return;
        const QByteArray payload = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        cleanupReply();

        if (error != QNetworkReply::NoError || payload.isEmpty() || !looksLikeImage(payload)) {
            if (fallBackToGrids) {
                // Steam answers 404 when a game has no library art, so this is a
                // normal miss rather than a failure to show the user.
                searchGridsFallback(gameId, m_pendingGameName);
                return;
            }
            emitFailed(gameId, Vanta::tr("The cover image could not be downloaded."));
            return;
        }

        const QString path = suggestedCoverPath(gameId, detectImageExtension(payload));
        // The cover is written with QSaveFile so an interrupted download cannot
        // leave a truncated image that the grid then paints as a broken card.
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            emitFailed(gameId, Vanta::tr("The cover image could not be saved to %1.").arg(path));
            return;
        }
        if (file.write(payload) != payload.size() || !file.commit()) {
            file.cancelWriting();
            emitFailed(gameId, Vanta::tr("The cover image could not be saved to %1.").arg(path));
            return;
        }
        if (QFileInfo(path).size() <= 0) {
            QFile::remove(path);
            emitFailed(gameId, Vanta::tr("The downloaded cover image was empty."));
            return;
        }
        // A previous fetch may have saved the same cover under another extension.
        for (const QString &other : {QStringLiteral(".jpg"), QStringLiteral(".png"),
                                     QStringLiteral(".webp"), QStringLiteral(".gif")}) {
            const QString stale = suggestedCoverPath(gameId, other);
            if (stale != path && QFileInfo::exists(stale))
                QFile::remove(stale);
        }
        emitFinished(gameId, path);
    });
}
