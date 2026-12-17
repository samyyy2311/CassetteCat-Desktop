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

// Subsonic, Navidrome and Jellyfin servers, as the Android app's data/streaming clients handle them. Secrets
// stay in the system's credential store and in memory for a request; QSettings holds the rest of the
// settings. QML only ever sees track details, never passwords, tokens or session keys.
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
    /// Why downloads are held back, such as a metered connection; empty while they can run.
    Q_PROPERTY(QString downloadsHeldBy READ downloadsHeldBy NOTIFY downloadsChanged)

  public:
    explicit StreamingController(const QString &settingsPath, QObject *parent = nullptr);
    static bool checkCertificateApproval();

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

    /// Keeps \p filePaths, server songs with the most wanted first, on this computer so they play without the server.
    /// Missing ones are fetched one at a time at \p kbps (0 for the original file), songs no longer listed are
    /// deleted, and the list is cut where \p limitBytes runs out.
    Q_INVOKABLE void syncDownloads(const QStringList &filePaths, qint64 limitBytes, int kbps);
    Q_INVOKABLE void removeDownloads();

    Q_INVOKABLE void connectSubsonic(const QString &serverUrl, const QString &username, const QString &password,
                                     bool trustCert = false);
    /// Signs in with a key made for this app in the server's settings, so the password is never kept.
    Q_INVOKABLE void connectSubsonicWithKey(const QString &serverUrl, const QString &key, bool trustCert = false);
    Q_INVOKABLE void connectJellyfin(const QString &serverUrl, const QString &username, const QString &password,
                                     bool trustCert = false);
    Q_INVOKABLE void approveCertificate(const QString &fingerprint);
    Q_INVOKABLE void startJellyfinQuickConnect(const QString &serverUrl, bool trustCert = false);
    Q_INVOKABLE void cancelJellyfinQuickConnect();
    Q_INVOKABLE bool isUnencryptedPublicUrl(const QString &serverUrl) const;
    /// Whether \p serverUrl, as typed, is the \p protocol server saved now.
    Q_INVOKABLE bool isSavedServer(const QString &protocol, const QString &serverUrl) const;
    /// Whether \p typed, an address as entered for \p protocol, leads to the same server as \p url.
    Q_INVOKABLE bool isSameServer(const QString &protocol, const QString &typed, const QUrl &url) const;
    Q_INVOKABLE void disconnectServer(const QString &protocol);
    Q_INVOKABLE void refreshLibrary();
    Q_INVOKABLE void setBlackoutEnabled(bool enabled);
    Q_INVOKABLE void setServerFavorite(const QString &filePath, bool favorite);
    Q_INVOKABLE QString remoteArtwork(const QString &filePath);
    Q_INVOKABLE void fetchServerLyrics(const QString &filePath, const QString &remoteId);
    /// Asks the Subsonic server which songs sound like \p filePath; servers that can't tell send nothing back.
    Q_INVOKABLE void fetchSoundsAlike(const QString &filePath);

    /// Where \p player can read a server song: its downloaded file, or an address on this computer that passes it on.
    QUrl streamSourceFor(const QString &source, const QString &remoteId, const QString &player = "player");
    /// Opens a server song for a speaker, passing \p range on. With \p transcode the server sends MP3 at 320 kbps.
    /// Unlike other requests it has no overall time limit, as a speaker reads a song only as fast as it plays it.
    /// The chosen stream quality for the current connection, or 0 for the original file.
    int streamLimitKbps() const;
    QNetworkReply *openForSpeaker(const QString &source, const QString &remoteId, bool transcode,
                                  const QByteArray &range);
    static bool isRemotePath(const QString &filePath);

    Q_INVOKABLE QVariantMap serverConfigSnapshot() const;
    /// Checks \p url and keeps it as \p protocol's away address, saved once signing in succeeds.
    Q_INVOKABLE bool setAwayUrl(const QString &protocol, const QString &url);
    Q_INVOKABLE void setStreamQuality(bool metered, int kbps);
    Q_INVOKABLE void saveServerQueue(const QStringList &filePaths, const QString &currentPath, qint64 positionMs);
    Q_INVOKABLE void checkServerQueue();
    /// Uses whichever of each connected server's addresses answers, its home network one first.
    Q_INVOKABLE void checkServerAddresses();
    static QVariantMap serverConfigSnapshot(const QString &settingsPath);
    static bool hasPinnedCertificate(const QString &settingsPath, const QUrl &url);

  signals:
    void remoteTracksChanged();
    void statusChanged();
    void remoteArtChanged();
    void remoteLibraryLoadingChanged();
    void serverConnected(const QString &protocol, const QString &displayName);
    void serverFailed(const QString &protocol, const QString &message);
    /// A sign-in stopped before sending anything, as the server at \p host showed a self-signed certificate nobody has
    /// approved. Signing in again after approveCertificate with this fingerprint goes through.
    void certificateApprovalNeeded(const QString &host, const QString &fingerprint, const QUrl &server);
    void jellyfinQuickConnectChanged();
    void serverFavoriteFailed(const QString &filePath);
    void serverLyricsFetched(const QString &filePath, const QString &lyrics, const QString &provider);
    /// Each song's file path with how closely it sounds like \p filePath, from 0 to 1.
    void soundsAlikeFound(const QString &filePath, const QVariantMap &scores);
    void downloadsChanged();
    void serverQueueFound(const QStringList &filePaths, const QString &currentPath, qint64 positionMs,
                          const QString &from);

  private:
    /// The server's stream of a song at \p kbps, 0 for the original file.
    QUrl serverSource(const QString &source, const QString &remoteId, int kbps) const;
    QString downloadsDir() const;
    /// The downloaded copy of a server song, or empty when there is none.
    QString downloadedFile(const QString &filePath) const;
    QVariantList downloadedTracks() const;
    QHash<QString, QString> downloadedFiles() const;
    void removeProviderDownloads(const QString &prefix);
    void saveStaleDownloads();
    void planDownloads();
    void downloadNext();
    void stopDownload();
    void countDownloads();
    /// The address requests for the server go to: its away address when only that answers.
    QString serverBase(const QString &protocol) const;
    QUrl signedSubsonicUrl(const QString &endpoint, const QList<QPair<QString, QString>> &extra = {}) const;
    /// The saved app key, else the saved password; empty when neither is saved.
    streaming::protocol::SubsonicAuth savedSubsonicAuth() const;
    void signInSubsonic(const QString &base, const QString &endpoint, const streaming::protocol::SubsonicAuth &auth,
                        const QString &secretName, const QString &secret, const QString &username, bool trustCert);
    QNetworkRequest jellyfinRequest(const QUrl &url, const QString &token = {});
    void saveAwayUrl(const QString &protocol, QSettings &settings);
    void probeServerAddress(const QString &protocol, const QStringList &candidates, quint64 check);
    QHash<QString, QString> m_activeBase;
    QHash<QString, QString> m_pendingAwayUrls;
    QHash<QString, quint64> m_addressChecks;
    void fetchJellyfinLyrics(const QString &filePath, const QString &remoteId);
    void fetchSubsonicLyrics(const QString &filePath, const QString &remoteId);
    void updateStatusTexts();
    void setRemoteTracks(const QVariantList &tracks);
    void replaceProviderTracks(const QString &prefix, const QVariantList &tracks);
    void removeProviderTracks(const QString &prefix);
    void setStatus(const QString &protocol, bool connected, const QString &status);
    void setRemoteLibraryLoading(bool loading);
    bool blackoutEnabled() const;
    QString deviceId();
    /// Tracks \p reply and optionally accepts only its self-signed trust errors.
    /// Registers \p reply for cancelling and trusted-certificate handling, and deletes it once its own queued
    /// handlers have run. Without \p deadline it has no overall time limit, for a song download or a speaker stream.
    QNetworkReply *trackReply(QNetworkReply *reply, bool allowSelfSigned = false, bool deadline = true);
    void pollJellyfinQuickConnect(const QString &base, const QString &secret, int attempt, bool trustCert, int count);
    void authenticateJellyfinQuickConnect(const QString &base, const QString &secret, int attempt, bool trustCert);
    void handleSslErrors(QNetworkReply *reply, const QUrl &originalUrl, bool allowSelfSigned,
                         const QList<QSslError> &errors);
    /// Whether to accept \p cert from \p url; \p connecting is true while the user is adding the server.
    bool acceptsCertificate(const QUrl &url, const QSslCertificate &cert, bool connecting);
    bool isServerCertTrusted(const QUrl &url, const QSslCertificate &cert = QSslCertificate()) const;
    QString friendlyError(QNetworkReply *reply, const QString &fallback);
    void beginRefresh();
    void finishRefreshStage(const QString &provider);
    void cancelPendingRequests();
    void refreshSubsonic(const QString &base, const streaming::protocol::SubsonicAuth &auth, int tokenSnapshot);
    void fetchSubsonicAlbumIds(const QString &base, const streaming::protocol::SubsonicAuth &auth, int offset,
                               std::shared_ptr<QStringList> ids, std::shared_ptr<QVariantList> out,
                               std::shared_ptr<bool> failed, int tokenSnapshot);
    void fetchSubsonicAlbum(const QString &base, const streaming::protocol::SubsonicAuth &auth,
                            std::shared_ptr<QStringList> ids, std::shared_ptr<QVariantList> out,
                            std::shared_ptr<int> nextIndex, std::shared_ptr<int> activeRequests,
                            std::shared_ptr<bool> failed, int tokenSnapshot);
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
    int m_remoteArtDownloads = 0;
    QList<QPointer<QNetworkReply>> m_pendingReplies;
    int m_subConnectToken = 0;
    int m_jellyConnectToken = 0;
    int m_subsonicRefreshToken = 0;
    int m_jellyfinRefreshToken = 0;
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
    // Too large for the space, or refused by the server; tried again when the space or quality changes.
    QSet<QString> m_downloadSkipped;
    // Failed on the server or network; asked for again at the next sync, so one failure doesn't hold up the rest.
    QSet<QString> m_downloadFailed;
    QSet<QString> m_staleDownloads;
    // Stale files a plan let go while still the right song, so they're used again if wanted. Not kept past a restart,
    // when they can usually be deleted.
    QSet<QString> m_setAsideDownloads;
    QPointer<QNetworkReply> m_download;
    QString m_downloadPath;
    qint64 m_downloadLimit = 0;
    int m_downloadKbps = 0;
    int m_downloadedCount = 0;
    qint64 m_downloadedBytes = 0;
    // Last, so its thread has ended before anything it reads is gone.
    std::unique_ptr<StreamRelay> m_relay;
};

namespace streaming {

// The vault probe is opt-in, as some unattended Windows sessions can't reach Credential Manager.
bool runSelfChecks(bool includeVaultProbe = false);
bool runDownloadSelfChecks();

} // namespace streaming
