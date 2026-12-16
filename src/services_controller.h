#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariantList>

#include <functional>
#include <optional>

class QNetworkReply;
class QSettings;

namespace services::detail {
inline constexpr int requestTimeoutMs = 15'000;
// MusicBrainz and LRCLIB ask callers to name the app and a way to reach its authors.
QNetworkRequest request(const QUrl &url);
} // namespace services::detail

class ServicesController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString listenBrainzProblem READ listenBrainzProblem NOTIFY listenBrainzProblemChanged)
    Q_PROPERTY(QStringList scrobbleSignInNeeded READ scrobbleSignInNeeded NOTIFY scrobbleSignInNeededChanged)
    Q_PROPERTY(int libraryLyricsFound READ libraryLyricsFound NOTIFY libraryLyricsChanged)
    Q_PROPERTY(int libraryLyricsTotal READ libraryLyricsTotal NOTIFY libraryLyricsChanged)
    Q_PROPERTY(int libraryLyricsLeft READ libraryLyricsLeft NOTIFY libraryLyricsChanged)
    Q_PROPERTY(int lovesLeft READ lovesLeft NOTIFY lovesChanged)

  public:
    explicit ServicesController(QObject *parent = nullptr);
    static bool selfCheck();

    Q_INVOKABLE QString getArtistImage(const QString &artist) const;
    // The name an artist's photo is kept under, the same for every way it's written.
    Q_INVOKABLE static QString canonicalArtistName(const QString &artist);
    Q_INVOKABLE QString localLyricsFor(const QString &filePath) const;
    Q_INVOKABLE QVariantMap chosenLyrics(const QString &title, const QString &artist, const QString &album) const;
    Q_INVOKABLE void cacheLyrics(const QString &title, const QString &artist, const QString &album,
                                 const QString &syncedLyrics, const QString &plainLyrics, const QString &provider);
    Q_INVOKABLE void fetchLyrics(const QString &title, const QString &artist, const QString &album,
                                 int durationSeconds);
    Q_INVOKABLE void searchLyrics(const QString &title, const QString &artist);
    Q_INVOKABLE void fetchLibraryLyrics(const QVariantList &tracks);
    Q_INVOKABLE void stopLibraryLyrics();
    int libraryLyricsFound() const;
    int libraryLyricsTotal() const;
    int libraryLyricsLeft() const;
    Q_INVOKABLE void fetchRadioStations(const QString &searchQuery = "", const QString &country = "",
                                        const QString &language = "", const QString &tag = "",
                                        const QString &sort = "votes", bool reverse = true);
    Q_INVOKABLE void cancelRadioRequests();
    Q_INVOKABLE void cancelNetworkRequests();
    Q_INVOKABLE void setBlackoutEnabled(bool enabled);
    Q_INVOKABLE void fetchArtistBio(const QString &artist);
    Q_INVOKABLE void fetchAlbumBio(const QString &album, const QString &artist);
    Q_INVOKABLE void fetchArtistImage(const QString &artist);
    /// Uses the picture at \p fileUrl as the artist's photo, ahead of any found online.
    Q_INVOKABLE bool chooseArtistImage(const QString &artist, const QUrl &fileUrl);
    /// Shows no photo for the artist.
    Q_INVOKABLE void hideArtistImage(const QString &artist);
    /// Forgets the photo chosen or found for the artist and looks online again.
    Q_INVOKABLE void findArtistImageAgain(const QString &artist);
    /// Tells the services how to find titles of the library's songs by an artist, which tell apart artists who
    /// share a name.
    void setArtistSongTitles(std::function<QStringList(const QString &)> titles);
    Q_INVOKABLE void openExternalUrl(const QString &url);
    Q_INVOKABLE void validateListenBrainzToken(const QString &token);
    Q_INVOKABLE void authenticateScrobbleAccount(const QString &service, const QString &username,
                                                 const QString &password);
    Q_INVOKABLE void scrobbleNowPlaying(const QVariantMap &track);
    Q_INVOKABLE void scrobbleTrack(const QVariantMap &track, qint64 timestampSec);
    Q_INVOKABLE void sendScrobbles();
    /// Marks a liked song as loved on the connected Last.fm, Libre.fm and ListenBrainz accounts, or clears it. Loves
    /// are sent one a second, so liking many songs at once stays under the services' rate limits.
    Q_INVOKABLE void loveTrack(const QVariantMap &track, bool loved);
    // Loves the liked songs each account lacks, and takes back loves the app sent for library songs no
    // longer liked. Songs outside the library are left alone.
    Q_INVOKABLE void syncLikes(const QVariantList &likedTracks, const QVariantList &libraryTracks);
    int lovesLeft() const {
        return int(m_loves.size());
    }
    Q_INVOKABLE void saveListenBrainzSession(const QString &token, const QString &userName);
    Q_INVOKABLE void disconnectListenBrainz();
    Q_INVOKABLE void disconnectScrobbleAccount(const QString &service);
    Q_INVOKABLE bool hasListenBrainzSession();
    QString listenBrainzProblem() const;
    QStringList scrobbleSignInNeeded() const;
    Q_INVOKABLE bool hasScrobbleSession(const QString &service);
    Q_INVOKABLE bool lastFmAvailable() const;
    Q_INVOKABLE void searchAlbumCovers(const QString &album, const QString &artist = "");
    Q_INVOKABLE void findMusicBrainzTags(const QVariantMap &track);
    Q_INVOKABLE void applyAlbumCover(const QString &album, const QString &artist, const QString &imageUrl,
                                     const QString &filePath = "");
    Q_INVOKABLE void checkForUpdates(bool manual = false);
    Q_INVOKABLE QVariantList releaseNotes(const QString &version) const;
    static int compareVersions(const QString &v1, const QString &v2);

  signals:
    void lyricsFetched(const QString &title, const QString &artist, const QString &lyrics, const QString &provider);
    void lyricsSearchResultsReady(const QVariantList &results);
    void libraryLyricsChanged();
    void lovesChanged();
    void lyricsSaved(const QString &key, const QString &text);
    void coverSearchResultsReady(const QVariantList &results);
    /// \p tags is empty without a confident match. \p problem is "off" when MusicBrainz is turned off or the app is
    /// offline, and "busy" when it kept refusing.
    void musicBrainzTagsReady(const QString &filePath, const QVariantMap &tags, const QString &problem);
    void coverSearchFailed(const QString &error);
    void coverApplied(const QString &album, const QString &artist, const QString &artworkPath, const QString &filePath);
    void radioStationsLoaded(const QVariantList &stations, bool failed);
    void artistBioLoaded(const QString &artist, const QString &bio);
    void albumBioLoaded(const QString &album, const QString &bio);
    void artistImageLoaded(const QString &artist, const QString &imageUrl);
    void listenBrainzValidationFinished(bool valid, const QString &userName, const QString &error);
    void listenBrainzProblemChanged();
    void scrobbleSignInNeededChanged();
    void scrobbleAccountAuthFinished(const QString &service, bool success, const QString &userName,
                                     const QString &error);
    void updateCheckFinished(bool updateAvailable, const QString &latestVersion, const QString &releaseUrl,
                             const QString &releaseNotes, bool manual);
    void updateCheckFailed(const QString &error, bool manual);

  private:
    static QVariantList releaseNotesFrom(const QString &changelog, const QString &version);
    enum class LyricsLookup { Found, Missing, Failed };
    void lookUpLyrics(const QVariantMap &song, std::function<void(LyricsLookup, const QString &)> done);
    void searchLyrics(const QString &title, const QString &artist,
                      std::function<void(LyricsLookup, const QString &)> done);
    void fetchNextLibraryLyrics();
    static QJsonArray deezerNamesakes(const QJsonArray &artists, const QString &key);
    static QJsonObject mostFollowed(const QJsonArray &namesakes);
    void pickDeezerArtist(const QString &artist, const QJsonArray &namesakes, const QStringList &songTitles);
    void useDeezerArtist(const QString &artist, const QJsonObject &entry);
    void setChosenArtistImage(const QString &artist, const QString &image);
    static bool serviceEnabled(const QSettings &settings, const QString &service);
    bool onlineEnabled() const;
    bool serviceEnabled(const QString &service) const;
    QNetworkReply *trackReply(QNetworkReply *reply);
    void publishArtistImage(const QString &artist, const QString &imageUrl);
    void downloadArtistImage(const QString &artist, const QString &imageUrl, const QString &service);
    void fetchWikipediaIntro(const QStringList &queries, int index, std::function<void(const QString &)> found,
                             std::function<void()> missing);
    void searchAudioDb(const QString &artist, std::function<void(const QJsonArray &)> handle);
    void setListenBrainzProblem(const QString &problem);
    void setScrobbleSignInNeeded(const QString &service, bool needed);
    QNetworkReply *submitToListenBrainz(const char *listenType, const QString &artist, const QString &title,
                                        const QString &album, qint64 listenedAt);
    static bool isWholeImage(const QByteArray &image);
    static QVariantMap musicBrainzTagsFrom(const QJsonObject &search, const QVariantMap &track);
    /// How long to wait before the next MusicBrainz request, which allows one a second.
    int nextMusicBrainzSlotMs();
    void requestMusicBrainzTags(const QNetworkRequest &request, const QVariantMap &track, quint64 lookup, int attempt);
    void searchDeezerCovers(quint64 requestToken, const QString &term, const QString &album, const QString &artist,
                            const QVariantList &results, const QSet<QString> &seen);
    void searchArchiveCovers(quint64 requestToken, const QString &album, const QString &artist,
                             const QVariantList &results, const QSet<QString> &seen, int retry = 0);
    void fetchArtistImageFromAudioDb(const QString &artist);
    void fetchArtistBioFromAudioDb(const QString &artist);
    void initScrobbleCredentials();
    void saveScrobbleSession(const QString &service, const QString &username, const QString &sessionKey);
    void postToScrobbleAccounts(const QMap<QString, QString> &params);
    QNetworkReply *postToScrobbleAccount(const QString &service, QMap<QString, QString> params);
    // Scrobbles stay on disk until every account they're for has answered, so plays made offline, or while a server
    // was down, are sent later.
    struct Scrobble {
        QString artist;
        QString title;
        QString album;
        qint64 at;
        QStringList to;
    };
    QList<Scrobble> m_scrobbles;
    bool m_scrobblesLoaded = false;
    bool m_scrobblesSending = false;
    // Asked for during a pass, which may already have skipped songs it would now send.
    bool m_scrobblesAgain = false;
    void loadScrobbles();
    void sendScrobble(qsizetype index, const QStringList &held);
    void saveScrobbles() const;
    void dropWaitingScrobbles(const QString &service);

    QNetworkAccessManager *m_net = nullptr;
    QHash<QString, QString> m_artistImages;
    // Photos chosen by hand, or chosenNoImage for none, which come before any found.
    QHash<QString, QString> m_chosenArtistImages;
    static constexpr const char *chosenNoImage = "none";
    std::function<QStringList(const QString &)> m_artistSongTitles;
    QSet<QString> m_artistImagePending;
    // Artists looked up since launch, with the services asked, so a name without a picture isn't searched for again on
    // every page that shows it.
    QSet<QString> m_artistImageSearched;
    void forgetArtistSearch(const QString &key);
    // The latest lookup of each song's tags.
    QHash<QString, quint64> m_tagLookups;
    quint64 m_lastTagLookup = 0;
    QPointer<QNetworkReply> m_radioReply;
    QList<QPointer<QNetworkReply>> m_pendingReplies;
    int m_radioRequestToken = 0;
    quint64 m_lyricsRequestToken = 0;
    QList<QVariantMap> m_libraryLyricsQueue;
    bool m_libraryLyricsRunning = false;
    struct Love {
        QString artist;
        QString title;
        bool loved;
        // The account records (service and username) this goes to, fixed when it's queued so it never reaches an
        // account signed in afterwards.
        QStringList to;
    };
    static QStringList lovedSongs(const QString &record);
    static void recordLove(const QString &record, const QString &song, bool loved);
    // Whether the account has the app's love, not counting one an unlove is on its way to take back.
    bool hasLove(const QString &record, const QString &song) const;
    void queueLove(const Love &love);
    using AccountLoves = QHash<QString, QSet<QString>>;
    void loveTrackOn(const QVariantMap &track, bool loved, const AccountLoves &onAccounts);
    // One page of an account's loves: \c total is the page count for Last.fm and Libre.fm, and the number of loves
    // for ListenBrainz. Empty when the reply isn't such a page.
    struct LovedPage {
        QSet<QString> songs;
        int total = 0;
    };
    static std::optional<LovedPage> lovedTracksPage(const QJsonObject &reply);
    static std::optional<LovedPage> feedbackPage(const QJsonObject &reply);
    struct LikesSync {
        QVariantList liked;
        QVariantList library;
        AccountLoves onAccounts;
        // Songs liked or unliked while the accounts were read, which keep that newer choice.
        QSet<QString> changed;
        int waiting = 0;
    };
    std::optional<LikesSync> m_likesSync;
    quint64 m_likesSyncId = 0;
    void readAccountLoves(const QString &service, quint64 sync, int position);
    void finishLikesSync();
    QStringList signedInServices() const;
    QStringList lovingServices() const;
    QList<Love> m_loves;
    QHash<QString, quint64> m_loveGenerations;
    // Unloves waiting for an answer. Their love stays recorded until the account takes them, so a failed one is
    // tried again, while liking the song again meanwhile still sends the love.
    QSet<QString> m_unloving;
    bool m_lovesRunning = false;
    void sendNextLove();
    void sendLove(const Love &love);
    void sendLoveToScrobblers(const Love &love);
    void sendLoveToListenBrainz(const Love &love);
    void sendListenBrainzFeedback(const QString &mbid, bool loved, const QString &key, const QString &record,
                                  const QString &token);
    int m_libraryLyricsFailures = 0;
    int m_libraryLyricsFound = 0;
    int m_libraryLyricsTotal = 0;
    quint64 m_libraryLyricsScan = 0;
    // Songs looked up while a scan runs, and whether lyrics were found; the scan may have read them beforehand.
    QHash<QString, bool> m_libraryLyricsHandled;
    quint64 m_coverRequestToken = 0;
    qint64 m_nextMusicBrainzRequestMs = 0;
    QString m_listenBrainzToken;
    QString m_listenBrainzProblem;
    // Accounts that no longer accept their saved sign-in.
    QStringList m_scrobbleSignInNeeded;
    QHash<QString, QString> m_scrobbleSessionKeys;
    bool m_scrobbleCredentialsLoaded = false;
};
