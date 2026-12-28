#pragma once

#include <QByteArray>
#include <QNetworkRequest>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

struct CoverCandidate
{
    QString gameId;
    QString gameName;
    int score = 0;
};

// One artwork option offered for a resolved game.
struct CoverArt
{
    QString gridId;
    QString fullUrl;
    QString thumbUrl;
    QString author;
    int width = 0;
    int height = 0;
    int upvotes = 0;
};

// Resolves a game name to cover artwork, lists the available artwork and
// downloads the one the user picks.
//
// Automatic fetching asks the Steam store for the app id first and takes the
// game's own portrait library art. The store-browse API supplies the current
// asset path, because newer releases no longer serve the legacy
// library_600x900.jpg URL. SteamGridDB is the fallback when Steam has no
// matching app or no library art for it.
//
// The artwork picker asks the same Steam store first and offers the game's
// library art as the first choice, then adds every SteamGridDB grid beside it,
// so customising starts from the cover automatic fetching would pick.
//
// Name resolution is deliberately forgiving: an exact case-insensitive match wins
// outright, otherwise the closest candidate is chosen by token-aligned similarity,
// so a typo such as "Testris" still finds "Tetris".
//
// Two entry points are offered:
//   fetchCover()    - resolve, take the first artwork and save it in one go.
//   listCoverArt()  - resolve, then report every artwork so a UI can offer a choice.
// A listing option always reports the *resolved* SteamGridDB game id, which is
// not the same thing as the Vanta game id carried through the signals; the Steam
// option carries its own store id instead.
class CoverFetcher : public QObject
{
    Q_OBJECT

public:
    explicit CoverFetcher(QObject *parent = nullptr);
    ~CoverFetcher() override;

    static QString defaultApiKey();
    static QString coversDirectory();
    static QString suggestedCoverPath(const QString &gameId, const QString &extension = QStringLiteral(".jpg"));
    static QString detectImageExtension(const QByteArray &payload);

    // Similarity in the range 0..100. Exposed for the fuzzy-match unit checks.
    static int similarity(const QString &query, const QString &candidate);

    void setApiKey(const QString &apiKey);
    bool hasApiKey() const;

    void fetchCover(const QString &gameId, const QString &gameName);
    void listCoverArt(const QString &gameId, const QString &gameName);
    void downloadCoverArt(const QString &gameId, const CoverArt &art);
    void downloadThumbnail(const QString &gridId, const QString &thumbUrl);

    // Continues the automatic fetch queue after an interactive artwork picker
    // closed without a choice. The picker suspends the queue while it is open,
    // and without this the remaining covers were never fetched that session.
    void resumeQueue();

    void cancel();

signals:
    void started(const QString &gameId);
    void resolved(const QString &gameId, const QString &matchedName, int score);
    void artworksListed(const QString &gameId, const QString &matchedName, const QList<CoverArt> &artworks);
    void thumbnailReady(const QString &gridId, const QByteArray &payload);
    void finished(const QString &gameId, const QString &coverPath);
    void failed(const QString &gameId, const QString &message);

private:
    enum class Mode { SaveFirst, ListArtworks };

    void searchByName(const QString &gameId, const QString &gameName);
    void searchSteam(const QString &gameId, const QString &gameName);
    void resolveSteamArt(const QString &gameId, const QString &gameName, int appId);
    void advanceWithoutSteam(const QString &gameId, const QString &gameName);
    void fetchSteamArtCandidate(const QString &gameId, const QString &gameName, int appId,
                                const QString &coverUrl);
    void continueListingGrids(const QString &gameId, const QString &gameName);
    void searchGridsFallback(const QString &gameId, const QString &gameName);
    void requestGrids(const QString &gameId, const QString &steamGridId, const QString &matchedName);
    void downloadImage(const QString &gameId, const QString &imageUrl, bool fallBackToGrids = false);
    void queueNextFetch();
    // Puts an automatic fetch that is about to be interrupted back in line.
    void requeueActiveFetch(const QString &interruptingGameId);
    void emitFailed(const QString &gameId, const QString &message);
    void emitFinished(const QString &gameId, const QString &coverPath);
    bool offerSteamArtOnly(const QString &gameId, const QString &matchedName);
    QNetworkRequest makeRequest(const QUrl &url) const;
    QNetworkRequest makePublicRequest(const QUrl &url) const;
    void cleanupReply();
    void cleanupThumbReplies();
    static QString sanitizeFileName(const QString &value);

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QList<QNetworkReply *> m_thumbReplies;
    QList<QPair<QString, QString>> m_fetchQueue;
    QString m_apiKey;
    QString m_pendingGameId;
    QString m_pendingGameName;
    // The Steam library art found by a listing request, offered as the first
    // picker choice. Empty in the automatic fetch path.
    CoverArt m_steamArt;
    Mode m_mode = Mode::SaveFirst;
};
