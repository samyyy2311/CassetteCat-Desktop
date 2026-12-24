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
// MusicBrainz and LRCLIB ask callers to identify the app and a contact.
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
    Q_PROPERTY(QStringList listenBrainzSaving READ listenBrainzSaving NOTIFY listenBrainzSavingChanged)

  public:
    explicit ServicesController(QObject *parent = nullptr);
    static bool selfCheck();

    Q_INVOKABLE QString getArtistImage(const QString &artist) const;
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
    Q_INVOKABLE bool chooseArtistImage(const QString &artist, const QUrl &fileUrl);
    Q_INVOKABLE void hideArtistImage(const QString &artist);
    Q_INVOKABLE void findArtistImageAgain(const QString &artist);
    /// Song titles tell apart artists sharing a name.
    void setArtistSongTitles(std::function<QStringList(const QString &)> titles);
    Q_INVOKABLE void openExternalUrl(const QString &url);
    Q_INVOKABLE void validateListenBrainzToken(const QString &token);
    Q_INVOKABLE void authenticateScrobbleAccount(const QString &service, const QString &username,
                                                 const QString &password);
    Q_INVOKABLE void scrobbleNowPlaying(const QVariantMap &track);
    Q_INVOKABLE void scrobbleTrack(const QVariantMap &track, qint64 timestampSec);
    Q_INVOKABLE void sendScrobbles();
    /// Sent one a second to stay under rate limits.
    Q_INVOKABLE void loveTrack(const QVariantMap &track, bool loved);
    Q_INVOKABLE void syncLikes(const QVariantList &likedTracks, const QVariantList &libraryTracks,
                               bool allFound = true);
    int lovesLeft() const {
        return int(m_loves.size());
    }
    Q_INVOKABLE void saveListenBrainzSession(const QString &token, const QString &userName);
    Q_INVOKABLE void disconnectListenBrainz();
    // A new private playlist each time, without the songs ListenBrainz can't find. One saves at a time.
    Q_INVOKABLE void saveToListenBrainz(const QString &playlistId, const QString &name, const QVariantList &tracks);
    QStringList listenBrainzSaving() const;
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
    /// Only copies set up by the Windows installer; the others update another way.
    Q_INVOKABLE bool canInstallUpdates() const;
    Q_INVOKABLE void downloadUpdate();
    /// Downloaded and checked, empty until then. Runs as the app closes.
    QString updateInstaller() const {
        return m_updateInstaller;
    }
    Q_INVOKABLE QVariantList releaseNotes(const QString &version) const;
    static int compareVersions(const QString &v1, const QString &v2);

  signals:
    void lyricsFetched(const QString &title, const QString &artist, const QString &lyrics, const QString &provider);
    void lyricsSearchResultsReady(const QVariantList &results);
    void libraryLyricsChanged();
    void lovesChanged();
    /// A hold on a service that stopped answering ran out, so waiting likes can go.
    void lovesHoldEnded();
    void lyricsSaved(const QString &key, const QString &text);
    void coverSearchResultsReady(const QVariantList &results);
    /// Empty without a confident match. \p problem is "off" when disabled or offline, "busy" when it kept refusing.
    void musicBrainzTagsReady(const QString &filePath, const QVariantMap &tags, const QString &problem);
    void coverSearchFailed(const QString &error);
    void coverApplied(const QString &album, const QString &artist, const QString &artworkPath, const QString &filePath);
    void radioStationsLoaded(const QVariantList &stations, bool failed);
    void artistBioLoaded(const QString &artist, const QString &bio);
    void albumBioLoaded(const QString &album, const QString &bio);
    void artistImageLoaded(const QString &artist, const QString &imageUrl);
    void listenBrainzValidationFinished(bool valid, const QString &userName, const QString &error);
    void listenBrainzProblemChanged();
    void listenBrainzSavingChanged();
    void listenBrainzPlaylistSaved(const QString &message);
    void scrobbleSignInNeededChanged();
    void scrobbleAccountAuthFinished(const QString &service, bool success, const QString &userName,
                                     const QString &error);
    void updateCheckFinished(bool updateAvailable, const QString &latestVersion, const QString &releaseUrl,
                             const QString &releaseNotes, bool manual);
    void updateCheckFailed(const QString &error, bool manual);
    void updateReady(const QString &version);
    void updateDownloadFailed();

  private:
    struct Update {
        QString version;
        QUrl url;
        QByteArray sha256;
    };
    static Update updateFrom(const QJsonObject &release);
    Update m_update;
    QString m_updateInstaller;
    bool m_updateDownloading = false;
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
    /// MusicBrainz allows one request a second.
    int nextMusicBrainzSlotMs();
    void requestMusicBrainzTags(const QNetworkRequest &request, const QVariantMap &track, quint64 lookup, int attempt);
    void searchOtherCovers(quint64 requestToken, const QString &album, const QString &artist,
                           const QVariantList &results, const QSet<QString> &seen);
    void searchArchiveCovers(quint64 requestToken, const QString &album, const QString &artist,
                             const QVariantList &results, const QSet<QString> &seen, int retry = 0);
    void fetchArtistImageFromAudioDb(const QString &artist);
    void fetchArtistBioFromAudioDb(const QString &artist);
    void initScrobbleCredentials();
    void saveScrobbleSession(const QString &service, const QString &username, const QString &sessionKey);
    void postToScrobbleAccounts(const QMap<QString, QString> &params);
    QNetworkReply *postToScrobbleAccount(const QString &service, QMap<QString, QString> params);
    // Kept on disk until every account answers, so offline plays send later.
    struct Scrobble {
        QString artist;
        QString title;
        QString album;
        qint64 at;
        QStringList to;
    };
    QList<Scrobble> m_scrobbles;
    bool m_scrobblesLoaded = false;
    mutable bool m_scrobbleSaveRetry = false;
    bool m_scrobblesSending = false;
    // Requested mid-pass, which may have skipped songs it would now send.
    bool m_scrobblesAgain = false;
    void loadScrobbles();
    void sendScrobble(qsizetype index, const QStringList &held);
    void saveScrobbles() const;
    void dropWaitingScrobbles(const QString &service);

    QNetworkAccessManager *m_net = nullptr;
    QHash<QString, QString> m_artistImages;
    // chosenNoImage means none; these win over any found.
    QHash<QString, QString> m_chosenArtistImages;
    static constexpr const char *chosenNoImage = "none";
    std::function<QStringList(const QString &)> m_artistSongTitles;
    QSet<QString> m_artistImagePending;
    QSet<QString> m_artistImageSearched;
    void forgetArtistSearch(const QString &key);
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
        // Fixed at queue time, so it never reaches an account signed in later.
        QStringList to;
    };
    static QStringList lovedSongs(const QString &record);
    static void recordLove(const QString &record, const QString &song, bool loved);
    // Not counting one an unlove is about to take back.
    bool hasLove(const QString &record, const QString &song) const;
    void queueLove(const Love &love);
    using AccountLoves = QHash<QString, QSet<QString>>;
    void loveTrackOn(const QVariantMap &track, bool loved, const AccountLoves &onAccounts);
    // \c total is the page count for Last.fm and Libre.fm, the love count for ListenBrainz.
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
        // Changed during the read, so they keep the newer choice.
        QSet<QString> changed;
        int waiting = 0;
        bool allFound = true;
    };
    std::optional<LikesSync> m_likesSync;
    quint64 m_likesSyncId = 0;
    void readAccountLoves(const QString &service, quint64 sync, int position, bool waited = false);
    void finishLikesSync();
    QStringList signedInServices() const;
    QStringList lovingServices() const;
    QList<Love> m_loves;
    // One request per account and song at a time, keyed like unloveId, so answers can't cross. A newer tap waits for
    // it.
    struct LoveInFlight {
        QString artist;
        QString title;
        bool loved;
    };
    QHash<QString, LoveInFlight> m_lovesInFlight;
    // Each song's latest tap, sent next if the request in flight is taken and differs.
    QHash<QString, bool> m_wantedLoves;
    bool startLove(const QString &record, const Love &love);
    void finishLove(const QString &record, const QString &song, bool taken);
    // Lookups that found no recording for an unlove of a song loved there, this launch.
    QHash<QString, int> m_unloveMisses;
    bool unloveGivenUp(const QString &record, const QString &song) const;
    bool m_lovesRunning = false;
    // Services that stopped answering or asked to slow down, held until the next likes sync or for 15 minutes.
    QHash<QString, qint64> m_lovesPaused;
    qint64 m_nextListenBrainzAt = 0;
    bool lovesHeld(const QString &service) const;
    bool listenBrainzOpen(const QString &token) const;
    void holdLoves(const QString &service);
    void endLovesHold(const QString &service, qint64 until);
    static void keepUnlove(const QString &record, const QString &artist, const QString &title);
    static void dropKeptUnlove(const QString &record, const QString &song);
    static QStringList likeServices(QStringList services);
    int listenBrainzDelay();
    static bool checkPlaylistSaves();
    static bool checkLoves();
    static bool checkKeptLoves();
    static bool checkUntaggedLoves();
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
    // The scan may have read them beforehand.
    QHash<QString, bool> m_libraryLyricsHandled;
    quint64 m_coverRequestToken = 0;
    qint64 m_nextMusicBrainzRequestMs = 0;
    QString m_listenBrainzToken;
    QString m_listenBrainzProblem;
    struct PlaylistSave {
        QString id;
        QString name;
        QVariantList songs;
        // One recording per song, empty for a song not found.
        QStringList recordings;
        int looked = 0;
        QString mbid;
        int added = 0;
        int retries = 0;
        QString token;
    };
    QList<PlaylistSave> m_playlistSaves;
    bool playlistSaveOpen() const;
    void runPlaylistSave();
    void postPlaylistSave(const QString &path, const QJsonObject &body,
                          const std::function<void(int status, const QJsonDocument &answer)> &done);
    void finishPlaylistSave(const QString &message);
    QStringList m_scrobbleSignInNeeded;
    QHash<QString, QString> m_scrobbleSessionKeys;
    bool m_scrobbleCredentialsLoaded = false;
};
