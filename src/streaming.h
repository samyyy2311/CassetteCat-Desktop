#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <QSslCertificate>
#include <QSslError>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

#include "stream_relay.h"
#include "streaming_protocols.h"

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;
class QSettings;
class QJsonObject;
class RemoteTrackModel;

namespace streaming::detail {
inline constexpr int requestTimeoutMs = 60'000;
}

// Secrets stay in the credential store and briefly in memory; QML never sees passwords, tokens or session keys.
class StreamingController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList remoteTracks READ remoteTracks NOTIFY remoteTracksChanged)
    Q_PROPERTY(bool subsonicConnected READ subsonicConnected NOTIFY statusChanged)
    Q_PROPERTY(bool jellyfinConnected READ jellyfinConnected NOTIFY statusChanged)
    Q_PROPERTY(QString subsonicStatus READ subsonicStatus NOTIFY statusChanged)
    Q_PROPERTY(QString jellyfinStatus READ jellyfinStatus NOTIFY statusChanged)
    Q_PROPERTY(bool jellyfinQuickConnecting READ jellyfinQuickConnecting NOTIFY jellyfinQuickConnectChanged)
    Q_PROPERTY(QString jellyfinQuickConnectCode READ jellyfinQuickConnectCode NOTIFY jellyfinQuickConnectChanged)
    Q_PROPERTY(bool remoteLibraryLoading READ remoteLibraryLoading NOTIFY remoteLibraryLoadingChanged)
    Q_PROPERTY(int remoteArtRevision READ remoteArtRevision NOTIFY remoteArtChanged)
    Q_PROPERTY(RemoteTrackModel *jellyfinModel READ jellyfinModel CONSTANT)
    Q_PROPERTY(RemoteTrackModel *subsonicModel READ subsonicModel CONSTANT)
    Q_PROPERTY(int downloadedCount READ downloadedCount NOTIFY downloadsChanged)
    Q_PROPERTY(qint64 downloadedBytes READ downloadedBytes NOTIFY downloadsChanged)
    Q_PROPERTY(int downloadsWaiting READ downloadsWaiting NOTIFY downloadsChanged)
    Q_PROPERTY(QString downloadsHeldBy READ downloadsHeldBy NOTIFY downloadsChanged)

  public:
    explicit StreamingController(const QString &settingsPath, QObject *parent = nullptr);
    static bool checkCertificateApproval();
    static bool checkFetchedListAge();
    static bool checkGoneServerSongs();

    QVariantList remoteTracks() const {
        return m_remoteTracks;
    }
    bool subsonicConnected() const {
        return m_subsonicConnected;
    }
    bool jellyfinConnected() const {
        return m_jellyfinConnected;
    }
    QString subsonicStatus() const {
        return m_subsonicStatus;
    }
    QString jellyfinStatus() const {
        return m_jellyfinStatus;
    }
    bool jellyfinQuickConnecting() const {
        return m_jellyfinQuickConnecting;
    }
    QString jellyfinQuickConnectCode() const {
        return m_jellyfinQuickConnectCode;
    }
    bool remoteLibraryLoading() const {
        return m_refreshing;
    }
    int remoteArtRevision() const {
        return m_remoteArtRevision;
    }
    RemoteTrackModel *jellyfinModel() const {
        return m_jellyfinModel;
    }
    RemoteTrackModel *subsonicModel() const {
        return m_subsonicModel;
    }
    int downloadedCount() const {
        return m_downloadedCount;
    }
    qint64 downloadedBytes() const {
        return m_downloadedBytes;
    }
    int downloadsWaiting() const {
        return int(m_downloadQueue.size()) + (m_download ? 1 : 0);
    }
    QString downloadsHeldBy() const;

    /// Fetches missing ones one by one at \p kbps (0 is original), deletes unlisted ones, and stops at \p limitBytes.
    Q_INVOKABLE void syncDownloads(const QStringList &filePaths, qint64 limitBytes, int kbps);
    Q_INVOKABLE void removeDownloads();

    Q_INVOKABLE void connectSubsonic(const QString &serverUrl, const QString &username, const QString &password,
                                     bool trustCert = false);
    /// So the password is never kept.
    Q_INVOKABLE void connectSubsonicWithKey(const QString &serverUrl, const QString &key, bool trustCert = false);
    Q_INVOKABLE void connectJellyfin(const QString &serverUrl, const QString &username, const QString &password,
                                     bool trustCert = false);
    Q_INVOKABLE void approveCertificate(const QString &fingerprint);
    Q_INVOKABLE void startJellyfinQuickConnect(const QString &serverUrl, bool trustCert = false);
    Q_INVOKABLE void cancelJellyfinQuickConnect();
    Q_INVOKABLE bool isUnencryptedPublicUrl(const QString &serverUrl) const;
    Q_INVOKABLE bool isSavedServer(const QString &protocol, const QString &serverUrl) const;
    Q_INVOKABLE bool isSameServer(const QString &protocol, const QString &typed, const QUrl &url) const;
    Q_INVOKABLE void disconnectServer(const QString &protocol);
    Q_INVOKABLE void refreshLibrary();
    Q_INVOKABLE QVariantList downloadedTracks() const;
    Q_INVOKABLE void setBlackoutEnabled(bool enabled);
    Q_INVOKABLE void setServerFavorite(const QString &filePath, bool favorite);
    Q_INVOKABLE QString remoteArtwork(const QString &filePath);
    // Missing from its server's last complete list this run. Unknown while that server hasn't loaded in full.
    Q_INVOKABLE bool serverSongGone(const QString &filePath) const;
    Q_INVOKABLE void fetchServerLyrics(const QString &filePath, const QString &remoteId);
    /// Servers that can't tell send nothing.
    Q_INVOKABLE void fetchSoundsAlike(const QString &filePath);

    /// The downloaded file, or a local relay address.
    QUrl streamSourceFor(const QString &source, const QString &remoteId, const QString &player = "player");
    /// No overall time limit, as a speaker reads at playback speed. 0 is the original file.
    int streamLimitKbps() const;
    QNetworkReply *openForSpeaker(const QString &source, const QString &remoteId, bool transcode,
                                  const QByteArray &range);
    static bool isRemotePath(const QString &filePath);

    Q_INVOKABLE QVariantMap serverConfigSnapshot() const;
    Q_INVOKABLE bool setAwayUrl(const QString &protocol, const QString &url);
    Q_INVOKABLE void setStreamQuality(bool metered, int kbps);
    Q_INVOKABLE void saveServerQueue(const QStringList &filePaths, const QString &currentPath, qint64 positionMs);
    Q_INVOKABLE void checkServerQueue();
    /// Home network first.
    Q_INVOKABLE void checkServerAddresses();
    /// After a song failed to play from the address in use.
    Q_INVOKABLE void tryOtherAddress(const QString &filePath);
    Q_INVOKABLE bool hasOtherAddress(const QString &filePath) const;
    Q_INVOKABLE bool isRemoteArtworkLoading(const QString &filePath) const;
    static QVariantMap serverConfigSnapshot(const QString &settingsPath);
    static bool hasPinnedCertificate(const QString &settingsPath, const QUrl &url);

  signals:
    void remoteTracksChanged();
    void addressChecked(const QString &protocol, bool answered);
    void statusChanged();
    void remoteArtChanged();
    void remoteLibraryLoadingChanged();
    void serverConnected(const QString &protocol, const QString &displayName);
    void serverFailed(const QString &protocol, const QString &message);
    /// The server refused the saved sign-in. Its songs, likes and downloads stay.
    void signInExpired(const QString &protocol);
    /// Stopped before sending anything; signing in again after approveCertificate goes through.
    void certificateApprovalNeeded(const QString &host, const QString &fingerprint, const QUrl &server);
    void jellyfinQuickConnectChanged();
    void serverFavoriteFailed(const QString &filePath);
    /// Songs just fetched from that server, unlike lists rebuilt from the cache or downloads.
    void serverTracksFetched(const QVariantList &tracks);
    /// Signed in or out, perhaps to another server or account that reuses song ids.
    void serverAccountChanged(const QString &protocol);
    void serverLyricsFetched(const QString &filePath, const QString &lyrics, const QString &provider);
    /// 0 to 1 per file path.
    void soundsAlikeFound(const QString &filePath, const QVariantMap &scores);
    void downloadsChanged();
    void serverQueueFound(const QStringList &filePaths, const QString &currentPath, qint64 positionMs,
                          const QString &from);

  private:
    /// 0 is the original file.
    QUrl serverSource(const QString &source, const QString &remoteId, int kbps) const;
    QString downloadsDir() const;
    QString downloadedFile(const QString &filePath) const;
    QHash<QString, QString> downloadedFiles() const;
    void removeProviderDownloads(const QString &prefix);
    void saveStaleDownloads();
    void planDownloads();
    void downloadNext();
    void stopDownload();
    void countDownloads();
    /// The away address when only that answers.
    QString serverBase(const QString &protocol) const;
    QUrl signedSubsonicUrl(const QString &endpoint, const QList<QPair<QString, QString>> &extra = {}) const;
    /// App key first, else password; empty when neither.
    streaming::protocol::SubsonicAuth savedSubsonicAuth() const;
    void signInSubsonic(const QString &base, const QString &endpoint, const streaming::protocol::SubsonicAuth &auth,
                        const QString &secretName, const QString &secret, const QString &username, bool trustCert);
    QNetworkRequest jellyfinRequest(const QUrl &url, const QString &token = {});
    void saveAwayUrl(const QString &protocol, QSettings &settings);
    void checkServerAddress(const QString &protocol, const QString &failed = {});
    void probeServerAddress(const QString &protocol, const QStringList &candidates, quint64 check);
    QHash<QString, QString> m_activeBase;
    QHash<QString, QString> m_pendingAwayUrls;
    QHash<QString, quint64> m_addressChecks;
    void fetchJellyfinLyrics(const QString &filePath, const QString &remoteId);
    void fetchSubsonicLyrics(const QString &filePath, const QString &remoteId);
    void updateStatusTexts();
    void setRemoteTracks(const QVariantList &tracks);
    void replaceProviderTracks(const QString &prefix, const QVariantList &tracks);
    void rememberCompleteList(const QString &protocol, const QVariantList &tracks, bool complete);
    void removeProviderTracks(const QString &prefix);
    void setStatus(const QString &protocol, bool connected, const QString &status);
    void setRemoteLibraryLoading(bool loading);
    bool blackoutEnabled() const;
    QString deviceId();
    /// Deleted after its queued handlers run. Without \p deadline there's no overall limit, for downloads and speakers.
    QNetworkReply *trackReply(QNetworkReply *reply, bool allowSelfSigned = false, bool deadline = true);
    void pollJellyfinQuickConnect(const QString &base, const QString &secret, int attempt, bool trustCert, int count);
    void authenticateJellyfinQuickConnect(const QString &base, const QString &secret, int attempt, bool trustCert);
    void handleSslErrors(QNetworkReply *reply, const QUrl &originalUrl, bool allowSelfSigned,
                         const QList<QSslError> &errors);
    /// \p connecting is true while the user adds the server.
    bool acceptsCertificate(const QUrl &url, const QSslCertificate &cert, bool connecting);
    bool isServerCertTrusted(const QUrl &url, const QSslCertificate &cert = QSslCertificate()) const;
    QString friendlyError(QNetworkReply *reply, const QString &fallback);
    void beginRefresh();
    void finishRefreshStage(const QString &provider);
    void askToSignInAgain(const QString &protocol);
    void cancelPendingRequests();
    void refreshSubsonic(const QString &base, const streaming::protocol::SubsonicAuth &auth, int tokenSnapshot);
    void fetchSubsonicAlbumIds(const QString &base, const streaming::protocol::SubsonicAuth &auth, int offset,
                               std::shared_ptr<QStringList> ids, std::shared_ptr<QVariantList> out,
                               std::shared_ptr<bool> failed, int tokenSnapshot);
    void fetchSubsonicAlbum(bool listComplete, const QString &base, const streaming::protocol::SubsonicAuth &auth,
                            std::shared_ptr<QStringList> ids, std::shared_ptr<QSet<QString>> loadedAlbums,
                            std::shared_ptr<QVariantList> out, std::shared_ptr<int> nextIndex,
                            std::shared_ptr<int> activeRequests, std::shared_ptr<bool> failed, int tokenSnapshot);
    void refreshJellyfin(const QString &base, const QString &userId, const QString &accessToken, int tokenSnapshot);
    void fetchJellyfinPage(const QString &base, const QString &userId, const QString &accessToken, int startIndex,
                           std::shared_ptr<QVariantList> out, int tokenSnapshot);
    void completeJellyfinLogin(const QString &base, const QJsonObject &result, QNetworkReply *reply, bool trustCert);
    static void saveCertificate(const QString &protocol, const QString &base, QNetworkReply *reply, bool trustCert,
                                QSettings &settings);

    QString m_settingsPath;
    QVariantList m_remoteTracks;
    bool m_subsonicConnected = false;
    bool m_jellyfinConnected = false;
    QString m_subsonicStatus;
    QString m_jellyfinStatus;
    int m_remoteArtRevision = 0;
    QHash<QString, QString> m_remoteArt;
    QHash<QString, QString> m_remoteArtSource;
    QSet<QString> m_remoteArtPending;
    QHash<QString, qint64> m_remoteArtFailedAt;
    bool m_remoteArtRetryScheduled = false;
    void scheduleArtRetry(qint64 delayMs);
    int m_remoteArtDownloads = 0;
    QList<QPointer<QNetworkReply>> m_pendingReplies;
    int m_subConnectToken = 0;
    int m_jellyConnectToken = 0;
    int m_subsonicRefreshToken = 0;
    int m_jellyfinRefreshToken = 0;
    // Likes sent to each server so far, and how many there were when its refresh began. A list from before a like or
    // unlike can't show whether the server took it, so it isn't given out as fetched.
    quint64 m_subsonicFavoriteChanges = 0;
    quint64 m_jellyfinFavoriteChanges = 0;
    quint64 m_subsonicFavoriteMark = 0;
    quint64 m_jellyfinFavoriteMark = 0;
    bool m_subsonicFetchAgain = false;
    bool m_jellyfinFetchAgain = false;
    bool fetchedListCurrent(const QString &protocol);
    // Lowercased, as liked paths are.
    QHash<QString, QSet<QString>> m_completeServerPaths;
    bool m_subsonicRefreshActive = false;
    bool m_jellyfinRefreshActive = false;
    bool m_refreshing = false;
    bool m_refreshQueued = false;
    bool m_jellyfinQuickConnecting = false;
    QString m_jellyfinQuickConnectCode;
    int m_jellyfinQuickConnectToken = 0;
    int m_pendingStages = 0;
    QNetworkAccessManager *m_net = nullptr;
    RemoteTrackModel *m_jellyfinModel = nullptr;
    RemoteTrackModel *m_subsonicModel = nullptr;
    QHash<QString, QString> m_pendingCertDigests;
    QString m_approvedCertDigest;
    QStringList m_downloadWanted;
    QStringList m_downloadQueue;
    // Retried when space or quality changes.
    QSet<QString> m_downloadSkipped;
    // Retried next sync, so one failure doesn't hold up the rest.
    QSet<QString> m_downloadFailed;
    QSet<QString> m_staleDownloads;
    // Reused if wanted again; not kept past a restart.
    QSet<QString> m_setAsideDownloads;
    QPointer<QNetworkReply> m_download;
    QString m_downloadPath;
    qint64 m_downloadLimit = 0;
    int m_downloadKbps = 0;
    int m_downloadedCount = 0;
    qint64 m_downloadedBytes = 0;
    // Last, so its thread ends before what it reads is gone.
    std::unique_ptr<StreamRelay> m_relay;
};

namespace streaming {

// Opt-in, as some unattended Windows sessions can't reach Credential Manager.
bool runSelfChecks(bool includeVaultProbe = false);
bool runDownloadSelfChecks();

} // namespace streaming
