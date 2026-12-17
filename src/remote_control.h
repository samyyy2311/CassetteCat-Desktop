#pragma once

#include <QByteArray>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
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

/// Lets the Android app control playback over the local network. It speaks the same HTTP API as the
/// CassetteCat hardware player, plus a bearer pairing code, so the phone reuses its device client.
class RemoteControlServer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    /// The code for pairing by address. Phones allowed from this computer get their own code instead.
    Q_PROPERTY(QString code READ code WRITE setCode NOTIFY codeChanged)
    /// The code as shown and copied, such as ABC234-B2JT. The end lets a phone check that it reached this computer.
    Q_PROPERTY(QString codeWithCheck READ codeWithCheck NOTIFY codeChanged)
    /// Phones allowed from this computer, as {name, code}; removing one unpairs only that phone.
    Q_PROPERTY(QVariantList pairedPhones READ pairedPhones WRITE setPairedPhones NOTIFY pairedPhonesChanged)
    Q_PROPERTY(QString address READ address NOTIFY addressChanged)
    /// Turned on, but phones can't connect because this computer couldn't start listening for them.
    Q_PROPERTY(bool startFailed READ startFailed NOTIFY enabledChanged)
    Q_PROPERTY(QString computerName READ computerName CONSTANT)
    Q_PROPERTY(QString controllerName READ controllerName NOTIFY controllerChanged)
    /// What a paired phone is playing itself, as {name, title, artist, isPlaying, positionMs, durationMs, updatedAt,
    /// volumePercent, artwork, filePath}; empty when none is. filePath is the same song in this library, if any.
    Q_PROPERTY(QVariantMap phonePlayback READ phonePlayback NOTIFY phonePlaybackChanged)
    Q_PROPERTY(int repeatMode MEMBER m_repeatMode)
    /// Changes whenever the queue does, so a controlling phone knows to fetch upNext again.
    Q_PROPERTY(int queueRevision MEMBER m_queueRevision)
    /// The next few queued tracks as {index, title, artist, durationMs, filePath, artworkUrl}; QML sets it on
    /// upNextNeeded.
    Q_PROPERTY(QVariantList upNext MEMBER m_upNext)
    /// Every guest song still waiting in the queue, however far down; set with upNext.
    Q_PROPERTY(QVariantList partyWaiting MEMBER m_partyWaiting)
    Q_PROPERTY(QStringList favoritePaths MEMBER m_favoritePaths NOTIFY favoritePathsChanged)
    Q_PROPERTY(QVariantList playlists MEMBER m_playlists)
    /// This computer's theme and accent, as { theme, accent, customColor, changedAt }, swapped with a phone that
    /// matches looks with it; the newer change wins, and a phone's newer look replaces this one.
    Q_PROPERTY(QVariantMap look MEMBER m_look NOTIFY lookChanged)
    Q_PROPERTY(bool lookSyncEnabled MEMBER m_lookSyncEnabled)
    Q_PROPERTY(QString pairingRequest READ pairingRequest NOTIFY pairingRequestChanged)
    Q_PROPERTY(bool pairingRequestIsGuest READ pairingRequestIsGuest NOTIFY pairingRequestChanged)
    /// The number the asking phone shows too, such as "179 574"; empty for a guest or a phone too old to show one.
    Q_PROPERTY(QString pairingNumber READ pairingNumber NOTIFY pairingRequestChanged)
    /// Where the asking phone is on the network.
    Q_PROPERTY(QString pairingAddress MEMBER m_pairingAddress NOTIFY pairingRequestChanged)
    /// Whether new phones are turned away for a while, after several attempts ended before showing a number.
    Q_PROPERTY(bool pairingPaused READ pairingPaused NOTIFY pairingPausedChanged)
    /// Whether a phone too old to show a number may ask; never once pairingNumberSeen.
    Q_PROPERTY(bool allowsUnnumbered MEMBER m_allowsUnnumbered NOTIFY allowsUnnumberedChanged)
    /// Whether a phone that showed a number has been paired.
    Q_PROPERTY(bool pairingNumberSeen MEMBER m_numberSeen NOTIFY pairingNumberSeenChanged)
    /// While on, phones can ask to join as guests. Guests only search the library and add songs to Up Next.
    Q_PROPERTY(bool partyMode READ partyMode WRITE setPartyMode NOTIFY partyChanged)
    /// Guests allowed in this party, as {name, code}; they lose their code when party mode turns off.
    Q_PROPERTY(QVariantList partyGuests READ partyGuests NOTIFY partyChanged)

  public:
    RemoteControlServer(PlayerController *player, LibraryController *library, QObject *parent = nullptr);

    bool enabled() const;
    void setEnabled(bool enabled);
    QString code() const;
    void setCode(const QString &code);
    QString codeWithCheck() const;
    QVariantList pairedPhones() const;
    void setPairedPhones(const QVariantList &phones);
    /// Whether a phone may already be paired. A code is made the first time the remote is on, and a phone that typed it
    /// isn't listed, so the code counts as well.
    Q_INVOKABLE bool usedBefore() const;
    Q_INVOKABLE void unpairPhone(const QString &code);
    bool startFailed() const;
    QString address() const;
    QString computerName() const;
    QString controllerName() const;
    Q_INVOKABLE void regenerateCode();
    Q_INVOKABLE void continueOnPhone();
    /// Asks the phone to stop controlling and reporting to this computer, while staying paired, so each plays its own
    /// music. It picks this up on its next poll or check-in.
    Q_INVOKABLE void disconnectPhone(const QString &name);
    Q_INVOKABLE void requestSync();
    QVariantMap phonePlayback() const;
    Q_INVOKABLE void sendToPhone(const QString &command);
    Q_INVOKABLE void playNextOnPhone(const QString &title, const QString &artist);
    QString pairingRequest() const;
    /// Allows or denies the phone in pairingRequest; once allowed, it receives the pairing code on its next check.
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
    /// A phone is about to read upNext; it's built only then, as building it can walk the whole library.
    void upNextNeeded();
    void queueTrackRequested(int index);
    void queueMoveRequested(int from, int to);
    void queueRemoveRequested(int index);
    void handoffRequested(const QVariantList &tracks, int index, qint64 positionMs, bool playing);
    void playNextRequested(const QString &title, const QString &artist);
    void favoritePathsChanged();
    void lookChanged();
    void pairingRequestChanged();
    /// A phone with a number to compare took over from \p name, which had none.
    void pairingReplaced(const QString &name);
    /// A phone asked to pair without a number and was turned away.
    void unnumberedRefused();
    void pairingPausedChanged();
    void allowsUnnumberedChanged();
    void pairingNumberSeenChanged();
    void likesChangeRequested(const QStringList &likePaths, const QStringList &unlikePaths);
    void playlistReceived(const QString &name, const QStringList &trackPaths, int sentCount);
    void partyChanged();
    /// A guest's song, to go in at queueIndex, or next when that is -1.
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
                     const QByteArray &body, const QHostAddress &peer, const QByteArray &deviceName = {});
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
    Response answerMedia(const QByteArray &path, const QUrlQuery &query);
    Response answerControl(const QByteArray &path, const QJsonObject &request, const QByteArray &deviceName);
    Response playFromLibrary(const QJsonObject &request);
    Response answerQueue(const QByteArray &path, const QJsonObject &request);
    Response answerSync(const QByteArray &path, const QJsonObject &request, const QByteArray &body,
                        const QByteArray &deviceName);
    Response libraryPage(const QUrlQuery &query) const;
    Response likesSnapshot() const;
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
    /// With several phones connected, the one in control stays until it goes quiet or another is used (\p acted).
    void noteController(const QByteArray &deviceName, bool acted);
    void forgetPhonePlayback();
    void checkAddress();

    PlayerController *m_player = nullptr;
    LibraryController *m_library = nullptr;
    QStringList m_favoritePaths;
    QVariantList m_playlists;
    int m_likesRevision = 0;
    mutable QHash<QString, QVariantMap> m_tracksById;
    QVariantMap m_look;
    bool m_lookSyncEnabled = false;
    QSslServer m_server;
    QUdpSocket m_discovery;
    QString m_code;
    // SHA-256 of the certificate phones are shown.
    QByteArray m_fingerprint;
    QVariantList m_pairedPhones;
    bool m_enabled = false;
    int m_repeatMode = 0;
    int m_queueRevision = 0;
    QVariantList m_upNext;
    // Every guest song after the playing one, as [{index, filePath, guest}].
    QVariantList m_partyWaiting;
    struct FailedCodes {
        int attempts = 0;
        QElapsedTimer lockedSince;
    };
    // Kept per device, so one guessing device can't lock the paired phone out.
    QHash<QHostAddress, FailedCodes> m_failedCodes;
    // Wrong codes from every address in the last minute, as a guessing device can change its own. Once there are too
    // many, only addresses that gave a right code before are answered.
    int m_recentFailures = 0;
    QElapsedTimer m_failuresSince;
    QSet<QHostAddress> m_knownPeers;
    bool lockedOut(const QHostAddress &peer, bool pairing = false) const;
    void noteFailedCode(const QHostAddress &peer);
    QString m_controllerName;
    // A controlling phone polls every couple of seconds; when it stops, it is no longer shown.
    QTimer m_controllerTimeout;
    bool m_handoffToPhone = false;
    // Long enough for a paused phone's slowest check-in, and no longer, so a phone connecting again later isn't sent
    // away.
    // Phones asked to disconnect, until they collect it.
    QHash<QString, QDeadlineTimer> m_disconnects;
    bool m_syncRequested = false;
    QVariantMap m_phonePlayback;
    QStringList m_phoneCommands;
    QJsonArray m_phonePlayNext;
    // A playing phone checks in every couple of seconds; when it stops, its strip goes away.
    QTimer m_phoneTimeout;
    QTimer m_addressCheck;
    enum class PairingAnswer { Waiting, Allowed, Denied };
    QString m_pairingRequestId;
    QString m_pairingRequestName;
    PairingAnswer m_pairingAnswer = PairingAnswer::Waiting;
    QTimer m_pairingTimeout;
    bool m_pairingRequestGuest = false;
    // SHA-256 of the phone's random bytes, until it sends the bytes themselves; the prompt waits for them.
    QByteArray m_pairingCommit;
    QByteArray m_pairingNonce;
    QString m_pairingNumber;
    QString m_pairingAddress;
    bool m_allowsUnnumbered = false;
    bool m_numberSeen = false;
    int m_abandonedPairings = 0;
    QElapsedTimer m_abandonedSince;
    QElapsedTimer m_refusedSince;
    QTimer m_pairingPause;
    void noteAbandonedPairing();
    bool m_partyMode = false;
    QVariantList m_partyGuests;
    // Guest songs still in Up Next, as path -> guest, in the order they were added.
    QList<std::pair<QString, QString>> m_partySongs;
    QString m_lastAddress;
};
