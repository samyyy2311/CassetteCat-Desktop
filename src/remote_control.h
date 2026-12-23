#pragma once

#include <functional>

#include <QByteArray>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QRandomGenerator>
#include <QSet>
#include <QString>
#include <QSslServer>
#include <QTimer>
#include <QUdpSocket>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class LibraryController;
class PlayerController;
class QHostAddress;
class QTcpSocket;
class QUrl;
class QUrlQuery;

/// Same HTTP API as the hardware player plus a bearer code, so the phone reuses its device client.
class RemoteControlServer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    /// For pairing by address; phones allowed here get their own code.
    Q_PROPERTY(QString code READ code WRITE setCode NOTIFY codeChanged)
    /// Set with the codes, which load once.
    Q_PROPERTY(bool codesUnread READ codesUnread NOTIFY codeChanged)
    /// Such as ABC234-B2JT; the end lets a phone verify it reached this computer.
    Q_PROPERTY(QString codeWithCheck READ codeWithCheck NOTIFY codeChanged)
    /// {name, code}; removing one unpairs only it.
    Q_PROPERTY(QVariantList pairedPhones READ pairedPhones WRITE setPairedPhones NOTIFY pairedPhonesChanged)
    Q_PROPERTY(QString address READ address NOTIFY addressChanged)
    /// On, but listening couldn't start.
    Q_PROPERTY(bool startFailed READ startFailed NOTIFY enabledChanged)
    Q_PROPERTY(QString computerName READ computerName CONSTANT)
    Q_PROPERTY(QString controllerName READ controllerName NOTIFY controllerChanged)
    /// {name, title, artist, isPlaying, positionMs, durationMs, updatedAt, volumePercent, artwork, filePath (local)}
    Q_PROPERTY(QVariantMap phonePlayback READ phonePlayback NOTIFY phonePlaybackChanged)
    Q_PROPERTY(int repeatMode MEMBER m_repeatMode)
    /// So a controlling phone refetches upNext.
    Q_PROPERTY(int queueRevision MEMBER m_queueRevision)
    /// {index, title, artist, durationMs, filePath, artworkUrl}; set by QML on upNextNeeded.
    Q_PROPERTY(QVariantList upNext MEMBER m_upNext)
    /// However far down; set with upNext.
    Q_PROPERTY(QVariantList partyWaiting MEMBER m_partyWaiting)
    Q_PROPERTY(QStringList favoritePaths MEMBER m_favoritePaths NOTIFY favoritePathsChanged)
    /// Songs from the signed-in servers, which the library doesn't hold; set by QML.
    Q_PROPERTY(QVariantList serverTracks MEMBER m_serverTracks NOTIFY serverTracksChanged)
    /// Title and artist of each liked server song when last seen, by path, so a hidden one still counts as liked.
    /// Saved by QML.
    Q_PROPERTY(QVariantMap likedServerKeys MEMBER m_likedServerKeys NOTIFY likedServerKeysChanged)
    Q_PROPERTY(QVariantList playlists MEMBER m_playlists)
    /// { theme, accent, customColor, changedAt }; the newer change wins.
    Q_PROPERTY(QVariantMap look MEMBER m_look NOTIFY lookChanged)
    Q_PROPERTY(bool lookSyncEnabled MEMBER m_lookSyncEnabled)
    Q_PROPERTY(QString pairingRequest READ pairingRequest NOTIFY pairingRequestChanged)
    Q_PROPERTY(bool pairingRequestIsGuest READ pairingRequestIsGuest NOTIFY pairingRequestChanged)
    /// Such as "179 574"; empty for guests and old phones.
    Q_PROPERTY(QString pairingNumber READ pairingNumber NOTIFY pairingRequestChanged)
    Q_PROPERTY(QString pairingAddress MEMBER m_pairingAddress NOTIFY pairingRequestChanged)
    /// After several attempts ended before showing a number.
    Q_PROPERTY(bool pairingPaused READ pairingPaused NOTIFY pairingPausedChanged)
    /// Never once pairingNumberSeen.
    Q_PROPERTY(bool allowsUnnumbered MEMBER m_allowsUnnumbered NOTIFY allowsUnnumberedChanged)
    Q_PROPERTY(bool pairingNumberSeen MEMBER m_numberSeen NOTIFY pairingNumberSeenChanged)
    /// Guests only search and add to Up Next.
    Q_PROPERTY(bool partyMode READ partyMode WRITE setPartyMode NOTIFY partyChanged)
    /// {name, code}; codes expire when party mode ends.
    Q_PROPERTY(QVariantList partyGuests READ partyGuests NOTIFY partyChanged)

  public:
    RemoteControlServer(PlayerController *player, LibraryController *library, QObject *parent = nullptr);

    bool enabled() const;
    void setEnabled(bool enabled);
    QString code() const;
    void setCode(const QString &code);
    /// Finds the computer's copy of a server song's cover, starting its download when there's none yet.
    void setCoverLookup(std::function<QString(const QString &filePath)> lookup) {
        m_coverLookup = std::move(lookup);
    }
    QString codeWithCheck() const;
    QVariantList pairedPhones() const;
    void setPairedPhones(const QVariantList &phones);
    /// The code counts too, as a phone that typed it isn't listed.
    Q_INVOKABLE bool usedBefore() const;
    /// Liked server songs that aren't loaded and share a title and artist with \p tracks, to unlike with them.
    Q_INVOKABLE QStringList hiddenLikedCopies(const QVariantList &tracks) const;
    /// A liked server song as last seen, with its title and artist as the server spells them.
    Q_INVOKABLE QVariantMap likedServerSong(const QString &path) const;
    /// Called when server covers arrive, so queued songs sent without one get it.
    void coversArrived();
    /// From the password store, else from the settings file as older versions kept them.
    Q_INVOKABLE void loadCodes(const QString &code, const QString &phones);
    /// False when there's no password store to hold the codes, so the settings file has to.
    Q_INVOKABLE bool saveCodes();
    /// Then neither copy is saved, or the next start would replace the store's codes with this run's.
    bool codesUnread() const;
    Q_INVOKABLE void unpairPhone(const QString &code);
    bool startFailed() const;
    QString address() const;
    QString computerName() const;
    QString controllerName() const;
    Q_INVOKABLE void regenerateCode();
    Q_INVOKABLE void continueOnPhone();
    /// Stays paired; picked up on its next poll or check-in.
    Q_INVOKABLE void disconnectPhone(const QString &name);
    Q_INVOKABLE void requestSync();
    QVariantMap phonePlayback() const;
    Q_INVOKABLE void sendToPhone(const QString &command);
    Q_INVOKABLE void playNextOnPhone(const QString &title, const QString &artist);
    QString pairingRequest() const;
    /// An allowed phone gets the code on its next check.
    Q_INVOKABLE void answerPairing(bool allow);
    bool pairingRequestIsGuest() const;
    QString pairingNumber() const;
    bool pairingPaused() const;
    Q_INVOKABLE void resumePairing();
    bool partyMode() const;
    void setPartyMode(bool on);
    QVariantList partyGuests() const;
    Q_INVOKABLE void removeGuest(const QString &name);

    static bool selfCheck();

  signals:
    void enabledChanged();
    void codeChanged();
    void pairedPhonesChanged();
    void addressChanged();
    void controllerChanged();
    void phonePlaybackChanged();
    void playRequested();
    void pauseRequested();
    void nextRequested();
    void previousRequested();
    void shuffleToggleRequested();
    void repeatCycleRequested();
    void volumeRequested(double volume);
    void seekRequested(qint64 positionMs);
    /// Built only then, as it can walk the whole library.
    void upNextNeeded();
    void queueTrackRequested(int index);
    void queueMoveRequested(int from, int to);
    void queueRemoveRequested(int index);
    void handoffRequested(const QVariantList &tracks, int index, qint64 positionMs, bool playing);
    void playNextRequested(const QString &title, const QString &artist);
    void favoritePathsChanged();
    void likedServerKeysChanged();
    void serverTracksChanged();
    void lookChanged();
    void pairingRequestChanged();
    void pairingReplaced(const QString &name);
    void unnumberedRefused();
    void pairingPausedChanged();
    void allowsUnnumberedChanged();
    void pairingNumberSeenChanged();
    void likesChangeRequested(const QStringList &likePaths, const QStringList &unlikePaths);
    void playlistReceived(const QString &name, const QStringList &trackPaths, int sentCount);
    void partyChanged();
    /// queueIndex -1 means next.
    void partySongRequested(const QVariantMap &track, int queueIndex, const QString &guest);

  private:
    struct Response {
        int status;
        QByteArray body;
        QByteArray contentType = "application/json";
        QString filePath;
    };

    static bool checkRequests();
    static bool checkPhone();
    static bool checkPairing();
    static bool checkLibraryData();
    static bool checkConnections();
    static bool checkParty();

    bool acceptsCode(const QByteArray &code) const;
    void serve(QTcpSocket *socket);
    void readRequest(QTcpSocket *socket, QTimer *deadline, qsizetype &requestBytes);
    Response respond(const QByteArray &method, const QByteArray &target, const QByteArray &authorization,
                     const QByteArray &body, const QHostAddress &peer, const QByteArray &deviceName = {},
                     const QByteArray &installId = {});
    Response startPairRequest(const QJsonObject &request, const QHostAddress &peer);
    Response revealPairRequest(const QJsonObject &request);
    Response answerPairRequest(const QByteArray &method, const QUrl &url, const QByteArray &body,
                               const QHostAddress &peer);
    QString guestFor(const QByteArray &code) const;
    Response answerGuest(const QByteArray &method, const QUrl &url, const QByteArray &body, const QString &guest);
    QJsonObject partyStatus(const QString &guest);
    void forgetPlayedPartySongs();
    bool partySongWaiting(const QString &filePath) const;
    Response answerGet(const QUrl &url, const QByteArray &deviceName);
    Response answerBackup(const QByteArray &method, const QByteArray &body, const QByteArray &deviceName,
                          const QString &installId);
    Response answerMedia(const QByteArray &path, const QUrlQuery &query);
    Response answerControl(const QByteArray &path, const QJsonObject &request, const QByteArray &deviceName);
    Response playFromLibrary(const QJsonObject &request);
    Response answerQueue(const QByteArray &path, const QJsonObject &request);
    Response answerSync(const QByteArray &path, const QJsonObject &request, const QByteArray &body,
                        const QByteArray &deviceName);
    Response libraryPage(const QUrlQuery &query) const;
    Response likesSnapshot() const;
    /// The library and server songs, as the heart sees them.
    QVariantList likeableTracks() const;
    Response playlistsForPhone() const;
    Response updatePhoneState(const QJsonObject &request, const QByteArray &deviceName);
    void takePhoneLook(const QJsonObject &phoneLook);
    Response startHandoff(const QJsonObject &request, const QByteArray &deviceName);
    Response applyPhoneLikes(const QJsonObject &request);
    Response savePhoneListens(const QJsonObject &request);
    Response savePhonePlaylist(const QJsonObject &request);
    QVariantMap libraryTrack(const QString &id) const;
    QHash<QString, QString> libraryPathsByKey() const;
    QByteArray discoveryReply(const QByteArray &datagram, const QHostAddress &peer) const;
    QJsonObject status(const QByteArray &deviceName);
    bool takeDisconnectRequest(const QByteArray &deviceName);
    bool disconnectRequestedFor(const QByteArray &deviceName) const;
    /// The controller stays until quiet or another is used (\p acted).
    void noteController(const QByteArray &deviceName, bool acted);
    void forgetPhonePlayback();
    void checkAddress();

    PlayerController *m_player = nullptr;
    LibraryController *m_library = nullptr;
    QStringList m_favoritePaths;
    QVariantList m_serverTracks;
    QVariantMap m_likedServerKeys;
    void rememberLikedServerKeys(bool forgetUnliked);
    QStringList hiddenLikedPaths(const QSet<QString> &keys) const;
    QVariantList m_playlists;
    std::function<QString(const QString &)> m_coverLookup;
    QString coverFile(const QVariantMap &track) const;
    QString artworkKeyFor(const QVariantMap &track) const;
    // Starts somewhere new each launch, as phones resync only when it differs from the one they last synced.
    int m_likesRevision = QRandomGenerator::global()->bounded(1, 1 << 30);
    mutable QHash<QString, QVariantMap> m_tracksById;
    QVariantMap m_look;
    bool m_lookSyncEnabled = false;
    QSslServer m_server;
    QUdpSocket m_discovery;
    QString m_code;
    // Of the certificate phones are shown.
    QByteArray m_fingerprint;
    QVariantList m_pairedPhones;
    // Saving then would overwrite phones the store holds but couldn't give.
    bool m_codesUnread = false;
    QString m_backupsDir;
    bool m_enabled = false;
    int m_repeatMode = 0;
    int m_queueRevision = 0;
    int m_queueCoverRevision = 0;
    QSet<QString> m_blankQueueCovers;
    QVariantList m_upNext;
    // [{index, filePath, guest}].
    QVariantList m_partyWaiting;
    struct FailedCodes {
        int attempts = 0;
        QElapsedTimer lockedSince;
    };
    // Per device, so a guessing device can't lock out the paired phone.
    QHash<QHostAddress, FailedCodes> m_failedCodes;
    // Across addresses, as a guesser can change its own; beyond the limit only known-good addresses are answered.
    int m_recentFailures = 0;
    QElapsedTimer m_failuresSince;
    QSet<QHostAddress> m_knownPeers;
    bool lockedOut(const QHostAddress &peer, bool pairing = false) const;
    void noteFailedCode(const QHostAddress &peer);
    QString m_controllerName;
    // A controlling phone polls every couple of seconds.
    QTimer m_controllerTimeout;
    bool m_handoffToPhone = false;
    // Long enough for a paused phone's slowest check-in, so a later reconnect isn't refused.
    QHash<QString, QDeadlineTimer> m_disconnects;
    bool m_syncRequested = false;
    QVariantMap m_phonePlayback;
    QStringList m_phoneCommands;
    QJsonArray m_phonePlayNext;
    // A playing phone checks in every couple of seconds.
    QTimer m_phoneTimeout;
    QTimer m_addressCheck;
    enum class PairingAnswer { Waiting, Allowed, Denied };
    QString m_pairingRequestId;
    QString m_pairingRequestName;
    PairingAnswer m_pairingAnswer = PairingAnswer::Waiting;
    QTimer m_pairingTimeout;
    bool m_pairingRequestGuest = false;
    // Commit of the phone's bytes; the prompt waits for the reveal.
    QByteArray m_pairingCommit;
    QByteArray m_pairingNonce;
    QString m_pairingNumber;
    QString m_pairingAddress;
    QHash<QString, QDeadlineTimer> m_declinedAddresses;
    bool m_allowsUnnumbered = false;
    bool m_numberSeen = false;
    int m_abandonedPairings = 0;
    QElapsedTimer m_abandonedSince;
    QElapsedTimer m_refusedSince;
    QTimer m_pairingPause;
    void noteAbandonedPairing();
    bool m_partyMode = false;
    QVariantList m_partyGuests;
    // path -> guest, in order added.
    QList<std::pair<QString, QString>> m_partySongs;
    QString m_lastAddress;
};
