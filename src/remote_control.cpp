#include "remote_control.h"
#include "local_http.h"

#include "app_paths.h"
#include "audio_metadata.h"
#include "credential_vault.h"
#include "remote_tls.h"
#include "self_check.h"
#include "library_controller.h"
#include "player_controller.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInformation>
#include <QNetworkDatagram>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QtEndian>

#include <algorithm>
#include <utility>
#include <cmath>

namespace {
// A match key is title, then artist.
bool realArtistKey(const QString &key) {
    return !LibraryController::noRealArtist(key.section(QChar(0x1f), 1));
}

constexpr quint16 kPreferredPort = 47800;
// Broadcast by the phone on kPreferredPort; the reply names this computer and its port.
constexpr char kDiscoveryProbe[] = "CASSETTECAT_DISCOVER";
constexpr qsizetype kMaxHeaderBytes = 8 * 1024;
constexpr qsizetype kMaxBodyBytes = 64 * 1024;
constexpr qsizetype kMaxSyncBytes = 16 * 1024 * 1024;
// The phone's backup holds its whole log, about 185 bytes a listen.
constexpr qsizetype kMaxBackupBytes = 64 * 1024 * 1024;
constexpr int kMaxFailedAttempts = 10;
// Across all addresses, within kLockoutMs.
constexpr int kMaxRecentFailures = 100;
// Abandoned before the number showed, across all addresses, within kPairingPauseMs.
constexpr int kMaxAbandonedPairings = 3;
constexpr int kPairingPauseMs = 10 * 60 * 1000;
// Else a device turned down asks again at once and keeps the one prompt busy.
constexpr int kDeclinedWaitMs = 2 * 60 * 1000;
constexpr int kPartySongsPerGuest = 3;
constexpr int kUpNextShown = 100;
constexpr int kMostUpNext = 1000;
constexpr qint64 kLockoutMs = 60 * 1000;
// No look-alike characters, as on Android.
constexpr char kCodeAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

// Keeps the previous backup, so one bad backup can't wipe the last good one.
bool saveBackup(const QString &path, const QByteArray &backup) {
    const QString previous = path + ".previous";
    if (QFile::exists(path)) {
        QFile::remove(previous);
        QFile::copy(path, previous);
    }
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(backup) == backup.size() && file.commit();
}

bool isInstallId(const QString &id) {
    static const QRegularExpression uuid("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$");
    return uuid.match(id).hasMatch();
}

// Phones that send no install ID share one backup, as before.
bool saveBackupFor(const QString &dir, const QString &id, const QString &name, const QByteArray &backup,
                   const QString &shared) {
    if (id.isEmpty())
        return saveBackup(shared, backup);
    QSaveFile nameFile(QDir(dir).filePath(id + ".name"));
    return QDir().mkpath(dir) && nameFile.open(QIODevice::WriteOnly) && nameFile.write(name.toUtf8()) >= 0 &&
           nameFile.commit() && saveBackup(QDir(dir).filePath(id + ".json"), backup);
}

void forgetBackupName(const QString &dir, const QString &name) {
    for (const QFileInfo &file : QDir(dir).entryInfoList({"*.name"}, QDir::Files)) {
        QFile nameFile(file.filePath());
        if (nameFile.open(QIODevice::ReadOnly) && QString::fromUtf8(nameFile.readAll()) == name) {
            nameFile.close();
            QFile::remove(file.filePath());
        }
    }
}

// The install ID only picks a backup; the pairing code already let the phone in. A reinstall gets a new ID, so it
// falls back to the newest backup saved under the same phone name, never one from another phone.
QString backupToRestore(const QString &dir, const QString &id, const QString &name, const QString &shared) {
    if (!id.isEmpty()) {
        const QString own = QDir(dir).filePath(id + ".json");
        if (QFileInfo::exists(own))
            return own;
        QFileInfo newest;
        for (const QFileInfo &file : QDir(dir).entryInfoList({"*.json"}, QDir::Files)) {
            QFile nameFile(QDir(dir).filePath(file.completeBaseName() + ".name"));
            if (!name.isEmpty() && nameFile.open(QIODevice::ReadOnly) &&
                QString::fromUtf8(nameFile.readAll()) == name &&
                (!newest.exists() || file.lastModified() > newest.lastModified()))
                newest = file;
        }
        if (newest.exists())
            return newest.filePath();
    }
    return QFileInfo::exists(shared) ? shared : QString();
}

QString libraryId(const QVariantMap &track) {
    return QString::fromLatin1(
        QCryptographicHash::hash(track.value("filePath").toString().toUtf8(), QCryptographicHash::Sha1)
            .toHex()
            .left(16));
}

QString randomCode() {
    QString code;
    for (int i = 0; i < 6; ++i)
        code += QChar(kCodeAlphabet[QRandomGenerator::system()->bounded(int(sizeof(kCodeAlphabet) - 1))]);
    return code;
}

// Mixes in the secret code, so no one without it can forge a matching certificate.
QString codeCheck(const QString &code, const QByteArray &fingerprint) {
    const QByteArray digest = QCryptographicHash::hash(
        QByteArrayLiteral("CassetteCat code 1\0") + code.toLatin1() + fingerprint, QCryptographicHash::Sha256);
    QString check;
    for (int i = 0; i < 4; ++i)
        check += QChar(kCodeAlphabet[digest[i] & 31]);
    return check;
}

QString matchingNumber(const QByteArray &fingerprint, const QByteArray &phoneBytes, const QByteArray &computerBytes) {
    const QByteArray digest =
        QCryptographicHash::hash(QByteArrayLiteral("CassetteCat number 1\0") + fingerprint + phoneBytes + computerBytes,
                                 QCryptographicHash::Sha256);
    const QString digits =
        QString::number(qFromBigEndian<quint32>(digest.constData()) % 1000000).rightJustified(6, QLatin1Char('0'));
    return digits.left(3) + ' ' + digits.mid(3);
}

QByteArray bytesFromHex(const QJsonValue &value, qsizetype size) {
    const QByteArray hex = value.toString().toUtf8();
    const QByteArray bytes = QByteArray::fromHex(hex);
    return bytes.size() == size && bytes.toHex() == hex ? bytes : QByteArray();
}

// Only the latest slider value or play/pause matters; others, like next, all count.
QString settledKind(const QString &command) {
    if (command == "play" || command == "pause")
        return "play";
    return command.contains(':') ? command.section(':', 0, 0) : QString();
}

QString artworkKey(const QVariantMap &track) {
    const QString filePath = track.value("filePath").toString();
    const QString source = filePath.isEmpty() ? track.value("artworkUrl").toString() : filePath;
    // Size in the key, so phones with an older smaller copy refetch.
    return source.isEmpty() ? QString() : QString::number(qHash(source + QString::number(kFullArtworkSize)), 16);
}

QString artworkPath(const QVariantMap &track) {
    const QString filePath = track.value("filePath").toString();
    const QUrl shown(track.value("artworkUrl").toString());
    const bool extracted = shown.isEmpty() || !shown.isLocalFile() ||
                           shown.toString() == extractEmbeddedArtwork(filePath) ||
                           shown.toString() == extractEmbeddedArtwork(filePath, kFullArtworkSize);
    if (!extracted)
        return QFileInfo::exists(shown.toLocalFile()) ? shown.toLocalFile() : QString();
    if (!QFileInfo::exists(filePath))
        return {};
    const QUrl full(extractEmbeddedArtwork(filePath, kFullArtworkSize));
    return full.isLocalFile() ? full.toLocalFile() : QString();
}

QByteArray reasonPhrase(int status) {
    switch (status) {
    case 200:
        return "OK";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 409:
        return "Conflict";
    case 413:
        return "Payload Too Large";
    case 426:
        return "Upgrade Required";
    case 500:
        return "Internal Server Error";
    default:
        return "Too Many Requests";
    }
}
} // namespace

RemoteControlServer::RemoteControlServer(PlayerController *player, LibraryController *library, QObject *parent)
    : QObject(parent), m_player(player), m_library(library) {
    m_backupsDir = phoneBackupsDir();
    connect(this, &RemoteControlServer::favoritePathsChanged, this, [this] {
        ++m_likesRevision;
        rememberLikedServerKeys(true);
    });
    connect(this, &RemoteControlServer::serverTracksChanged, this, [this] {
        ++m_likesRevision;
        rememberLikedServerKeys(false);
    });
    connect(m_library, &LibraryController::tracksChanged, this, [this] {
        ++m_likesRevision;
        m_tracksById.clear();
    });
    connect(&m_server, &QTcpServer::pendingConnectionAvailable, this, [this] {
        while (QTcpSocket *socket = m_server.nextPendingConnection())
            serve(socket);
    });
    // Routers can change the address without dropping, so it's also rechecked periodically.
    m_pairingTimeout.setSingleShot(true);
    connect(&m_pairingTimeout, &QTimer::timeout, this, [this] {
        if (!pairingRequest().isEmpty()) {
            answerPairing(false);
            // Unanswered isn't turned down.
            m_declinedAddresses.remove(m_pairingAddress);
            return;
        }
        if (!m_pairingCommit.isEmpty())
            noteAbandonedPairing();
        m_pairingRequestId.clear();
        m_pairingRequestName.clear();
        m_pairingCommit.clear();
        m_pairingRequestGuest = false;
        m_pairingAnswer = PairingAnswer::Waiting;
    });
    m_pairingPause.setSingleShot(true);
    m_pairingPause.setInterval(kPairingPauseMs);
    connect(&m_pairingPause, &QTimer::timeout, this, &RemoteControlServer::resumePairing);
    m_addressCheck.setInterval(15 * 1000);
    connect(&m_addressCheck, &QTimer::timeout, this, &RemoteControlServer::checkAddress);
    if (QNetworkInformation::loadDefaultBackend())
        connect(QNetworkInformation::instance(), &QNetworkInformation::reachabilityChanged, this,
                &RemoteControlServer::checkAddress);
    else
        qWarning() << "Phone remote cannot follow network changes on this system";
    m_controllerTimeout.setSingleShot(true);
    m_controllerTimeout.setInterval(12 * 1000);
    connect(&m_controllerTimeout, &QTimer::timeout, this, [this] {
        m_controllerName.clear();
        m_handoffToPhone = false;
        emit controllerChanged();
    });
    m_phoneTimeout.setSingleShot(true);
    connect(&m_phoneTimeout, &QTimer::timeout, this, &RemoteControlServer::forgetPhonePlayback);
    connect(&m_discovery, &QUdpSocket::readyRead, this, [this] {
        while (m_discovery.hasPendingDatagrams()) {
            const QNetworkDatagram datagram = m_discovery.receiveDatagram(64);
            const QByteArray reply = discoveryReply(datagram.data(), datagram.senderAddress());
            if (!reply.isEmpty())
                m_discovery.writeDatagram(datagram.makeReply(reply));
        }
    });
}

bool RemoteControlServer::enabled() const {
    return m_enabled;
}

void RemoteControlServer::setEnabled(bool enabled) {
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (enabled) {
        if (m_code.isEmpty() && !m_codesUnread)
            regenerateCode();
        // Phones only use TLS, so without a certificate it doesn't listen.
        const QSslConfiguration tls = remoteTlsConfiguration();
        // Empty without a certificate.
        m_fingerprint = tls.localCertificate().digest(QCryptographicHash::Sha256);
        if (tls.localCertificate().isNull()) {
            qWarning() << "Phone remote is off: no TLS certificate";
        } else {
            m_server.setSslConfiguration(tls);
            if (!m_server.listen(QHostAddress::Any, kPreferredPort) && !m_server.listen(QHostAddress::Any))
                qWarning().noquote() << "Phone remote could not listen:" << m_server.errorString();
        }
        emit codeChanged();
        if (!m_discovery.bind(QHostAddress::AnyIPv4, kPreferredPort, QUdpSocket::ShareAddress))
            qWarning().noquote() << "Phone remote cannot be found automatically:" << m_discovery.errorString();
    } else {
        m_server.close();
        m_discovery.close();
        m_failedCodes.clear();
        setPartyMode(false);
    }
    if (enabled)
        m_addressCheck.start();
    else
        m_addressCheck.stop();
    emit enabledChanged();
    checkAddress();
}

void RemoteControlServer::checkAddress() {
    const QString current = address();
    if (current == m_lastAddress)
        return;
    m_lastAddress = current;
    emit addressChanged();
}

QString RemoteControlServer::controllerName() const {
    return m_controllerName;
}

void RemoteControlServer::continueOnPhone() {
    if (!m_controllerName.isEmpty())
        m_handoffToPhone = true;
}

void RemoteControlServer::disconnectPhone(const QString &name) {
    m_disconnects.insert(name, QDeadlineTimer(75 * 1000));
    if (m_controllerName == name) {
        m_controllerName.clear();
        m_controllerTimeout.stop();
        m_handoffToPhone = false;
        emit controllerChanged();
    }
    if (m_phonePlayback.value("name") == name)
        forgetPhonePlayback();
}

void RemoteControlServer::forgetPhonePlayback() {
    m_phonePlayback.clear();
    m_phoneCommands.clear();
    m_phonePlayNext = {};
    m_phoneTimeout.stop();
    emit phonePlaybackChanged();
}

bool RemoteControlServer::disconnectRequestedFor(const QByteArray &deviceName) const {
    const auto it = m_disconnects.constFind(QString::fromUtf8(deviceName));
    return !deviceName.isEmpty() && it != m_disconnects.cend() && !it->hasExpired();
}

bool RemoteControlServer::takeDisconnectRequest(const QByteArray &deviceName) {
    if (!disconnectRequestedFor(deviceName))
        return false;
    m_disconnects.remove(QString::fromUtf8(deviceName));
    return true;
}

QVariantMap RemoteControlServer::phonePlayback() const {
    return m_phonePlayback;
}

void RemoteControlServer::requestSync() {
    // A playing phone hears through its check-in, a controlling one through its poll.
    sendToPhone("sync");
    m_syncRequested = true;
}

void RemoteControlServer::sendToPhone(const QString &command) {
    if (m_phonePlayback.isEmpty())
        return;
    const QString kind = settledKind(command);
    if (!kind.isEmpty())
        m_phoneCommands.removeIf([&](const QString &queued) { return settledKind(queued) == kind; });
    // A command that doesn't fit isn't sent or shown.
    if (m_phoneCommands.size() >= 8)
        return;
    m_phoneCommands.append(command);
    if (kind.isEmpty())
        return;
    // The phone hears it seconds later, so the controls show the effect now and a second press acts on the first.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_phonePlayback.value("isPlaying").toBool()) {
        const double elapsed = now - m_phonePlayback.value("updatedAt").toLongLong();
        m_phonePlayback["positionMs"] = qMin(m_phonePlayback.value("positionMs").toDouble() + elapsed,
                                             m_phonePlayback.value("durationMs").toDouble());
    }
    m_phonePlayback["updatedAt"] = now;
    if (kind == "play")
        m_phonePlayback["isPlaying"] = command == "play";
    else if (kind == "seek")
        m_phonePlayback["positionMs"] = command.section(':', 1).toDouble();
    else if (kind == "volume")
        m_phonePlayback["volumePercent"] = command.section(':', 1).toInt();
    emit phonePlaybackChanged();
}

QString RemoteControlServer::pairingRequest() const {
    return m_pairingAnswer == PairingAnswer::Waiting && m_pairingCommit.isEmpty() ? m_pairingRequestName : QString();
}

QString RemoteControlServer::pairingNumber() const {
    return m_pairingNumber;
}

void RemoteControlServer::answerPairing(bool allow) {
    // Without the phone's bytes there's no prompt yet.
    if (pairingRequest().isEmpty())
        return;
    m_pairingAnswer = allow ? PairingAnswer::Allowed : PairingAnswer::Denied;
    if (!allow)
        m_declinedAddresses.insert(m_pairingAddress, QDeadlineTimer(kDeclinedWaitMs));
    // The phone checks every second, so the answer is held only briefly.
    m_pairingTimeout.start(10 * 1000);
    emit pairingRequestChanged();
}

bool RemoteControlServer::pairingPaused() const {
    return m_pairingPause.isActive();
}

void RemoteControlServer::resumePairing() {
    m_pairingPause.stop();
    m_abandonedPairings = 0;
    emit pairingPausedChanged();
}

// A man in the middle could otherwise restart unseen until the numbers match by chance.
void RemoteControlServer::noteAbandonedPairing() {
    if (!m_abandonedSince.isValid() || m_abandonedSince.elapsed() >= kPairingPauseMs) {
        m_abandonedSince.start();
        m_abandonedPairings = 0;
    }
    if (++m_abandonedPairings < kMaxAbandonedPairings)
        return;
    m_pairingPause.start();
    emit pairingPausedChanged();
}

bool RemoteControlServer::pairingRequestIsGuest() const {
    return m_pairingRequestGuest;
}

bool RemoteControlServer::partyMode() const {
    return m_partyMode;
}

void RemoteControlServer::setPartyMode(bool on) {
    if (m_partyMode == on)
        return;
    m_partyMode = on;
    if (!on) {
        m_partyGuests.clear();
        m_partySongs.clear();
        // Also revokes an uncollected guest approval.
        if (m_pairingRequestGuest && !m_pairingRequestId.isEmpty()) {
            m_pairingAnswer = PairingAnswer::Denied;
            m_pairingTimeout.start(10 * 1000);
            emit pairingRequestChanged();
        }
    }
    emit partyChanged();
}

QVariantList RemoteControlServer::partyGuests() const {
    return m_partyGuests;
}

void RemoteControlServer::removeGuest(const QString &name) {
    if (m_partyGuests.removeIf([&](const QVariant &guest) { return guest.toMap().value("name") == name; }) == 0)
        return;
    m_partySongs.removeIf([&](const auto &song) { return song.second == name; });
    emit partyChanged();
}

QString RemoteControlServer::guestFor(const QByteArray &code) const {
    if (!m_partyMode || code.isEmpty())
        return {};
    for (const QVariant &value : m_partyGuests) {
        const QVariantMap guest = value.toMap();
        if (guest.value("code").toString().toLatin1() == code)
            return guest.value("name").toString();
    }
    return {};
}

namespace {
// Each guest's nth song goes after every other guest's nth. -1 is right after the playing song.
int partyInsertIndex(const QVariantList &waiting, const QHash<QString, QString> &partySongs, const QString &guest) {
    QHash<QString, int> turns;
    for (const QVariant &item : waiting) {
        const QString path = item.toMap().value("filePath").toString();
        if (partySongs.contains(path))
            ++turns[partySongs.value(path)];
    }
    const int turn = turns.value(guest) + 1;
    turns.clear();
    int index = -1;
    for (const QVariant &item : waiting) {
        const QVariantMap track = item.toMap();
        const QString path = track.value("filePath").toString();
        if (partySongs.contains(path) && ++turns[partySongs.value(path)] <= turn)
            index = track.value("index").toInt() + 1;
    }
    return index;
}
} // namespace

bool RemoteControlServer::partySongWaiting(const QString &filePath) const {
    return std::any_of(m_partyWaiting.cbegin(), m_partyWaiting.cend(),
                       [&](const QVariant &item) { return item.toMap().value("filePath").toString() == filePath; });
}

void RemoteControlServer::forgetPlayedPartySongs() {
    emit upNextNeeded(kUpNextShown);
    // While radio plays, the music queue waits.
    if (m_player->currentTrack().value("format").toString() == u"STREAM")
        return;
    m_partySongs.removeIf([&](const auto &song) { return !partySongWaiting(song.first); });
}

QJsonObject RemoteControlServer::partyStatus(const QString &guest) {
    forgetPlayedPartySongs();
    const QHash<QString, QString> guests(m_partySongs.cbegin(), m_partySongs.cend());
    QJsonArray upNext;
    for (const QVariant &item : std::as_const(m_upNext)) {
        const QVariantMap track = item.toMap();
        upNext.append(QJsonObject{{"title", track.value("title").toString()},
                                  {"artist", track.value("artist").toString()},
                                  {"guest", guests.value(track.value("filePath").toString())}});
    }
    const QVariantMap playing = m_player->currentTrack();
    return {{"title", playing.value("title").toString()},
            {"artist", playing.value("artist").toString()},
            {"upNext", upNext},
            {"waiting", int(std::count_if(m_partySongs.cbegin(), m_partySongs.cend(),
                                          [&](const auto &song) { return song.second == guest; }))},
            {"limit", kPartySongsPerGuest}};
}

RemoteControlServer::Response RemoteControlServer::answerGuest(const QByteArray &method, const QUrl &url,
                                                               const QByteArray &body, const QString &guest) {
    const QByteArray path = url.path().toLatin1();
    if (method == "GET" && path == "/api/library")
        return libraryPage(QUrlQuery(url));
    if (method == "GET" && path == "/api/party")
        return {200, QJsonDocument(partyStatus(guest)).toJson(QJsonDocument::Compact)};
    if (method != "POST" || path != "/api/party/add")
        return {403, {}};
    const QVariantMap track = libraryTrack(QJsonDocument::fromJson(body).object().value("id").toString());
    if (track.isEmpty())
        return {400, {}};
    QJsonObject status = partyStatus(guest);
    const QString filePath = track.value("filePath").toString();
    const bool queued =
        m_player->currentTrack().value("filePath").toString() == filePath || partySongWaiting(filePath) ||
        std::any_of(m_upNext.cbegin(), m_upNext.cend(),
                    [&](const QVariant &item) { return item.toMap().value("filePath").toString() == filePath; });
    if (queued)
        return {409, QJsonDocument(QJsonObject{{"error", "queued"}}).toJson(QJsonDocument::Compact)};
    if (status.value("waiting").toInt() >= kPartySongsPerGuest)
        return {429, QJsonDocument(QJsonObject{{"error", "limit"}}).toJson(QJsonDocument::Compact)};
    const int index =
        partyInsertIndex(m_partyWaiting, QHash<QString, QString>(m_partySongs.cbegin(), m_partySongs.cend()), guest);
    m_partySongs.append({filePath, guest});
    emit partySongRequested(track, index, guest);
    status = partyStatus(guest);
    // The queue can refuse, as during radio.
    if (!partySongWaiting(filePath)) {
        m_partySongs.removeOne({filePath, guest});
        return {409, QJsonDocument(QJsonObject{{"error", "unavailable"}}).toJson(QJsonDocument::Compact)};
    }
    return {200, QJsonDocument(status).toJson(QJsonDocument::Compact)};
}

void RemoteControlServer::playNextOnPhone(const QString &title, const QString &artist) {
    if (!m_phonePlayback.isEmpty() && m_phonePlayNext.size() < 8)
        m_phonePlayNext.append(QJsonObject{{"title", title}, {"artist", artist}});
}

QString RemoteControlServer::code() const {
    return m_code;
}

QString RemoteControlServer::codeWithCheck() const {
    return m_code.isEmpty() || m_fingerprint.isEmpty() ? m_code : m_code + '-' + codeCheck(m_code, m_fingerprint);
}

bool RemoteControlServer::startFailed() const {
    return m_enabled && !m_server.isListening();
}

void RemoteControlServer::setCode(const QString &code) {
    if (m_code == code)
        return;
    m_code = code;
    emit codeChanged();
}

QString RemoteControlServer::address() const {
    if (!m_server.isListening())
        return {};
    const QString ip = localIpv4();
    return ip.isEmpty() ? QString() : ip + ':' + QString::number(m_server.serverPort());
}

QString RemoteControlServer::computerName() const {
#ifdef CASSETTECAT_DEV_BUILD
    return QSysInfo::machineHostName() + " (Dev)";
#else
    return QSysInfo::machineHostName();
#endif
}

QVariantList RemoteControlServer::pairedPhones() const {
    return m_pairedPhones;
}

void RemoteControlServer::setPairedPhones(const QVariantList &phones) {
    if (m_pairedPhones == phones)
        return;
    m_pairedPhones = phones;
    emit pairedPhonesChanged();
}

bool RemoteControlServer::usedBefore() const {
    return !m_code.isEmpty() || !m_pairedPhones.isEmpty();
}

void RemoteControlServer::loadCodes(const QString &code, const QString &phones) {
    const QJsonObject stored = QJsonDocument::fromJson(CredentialVault().loadSecret("phoneRemote").toUtf8()).object();
    m_codesUnread = CredentialVault::unavailable();
    const QVariantList saved = QJsonDocument::fromJson(phones.toUtf8()).array().toVariantList();
    // The settings file holds codes only from before the store or after a failed save to it, so they're newer.
    const bool fromSettings = stored.isEmpty() || !code.isEmpty() || !saved.isEmpty();
    // Both before either signal, as each change saves the two together.
    m_code = fromSettings ? code : stored.value("code").toString();
    m_pairedPhones = fromSettings ? saved : stored.value("phones").toArray().toVariantList();
    emit codeChanged();
    emit pairedPhonesChanged();
}

bool RemoteControlServer::codesUnread() const {
    return m_codesUnread;
}

bool RemoteControlServer::saveCodes() {
    if (m_codesUnread)
        return false;
    CredentialVault vault;
    if (m_code.isEmpty() && m_pairedPhones.isEmpty()) {
        vault.clearSecret("phoneRemote");
        return true;
    }
    const QJsonObject codes{{"code", m_code}, {"phones", QJsonArray::fromVariantList(m_pairedPhones)}};
    return vault.saveSecret("phoneRemote", QString::fromUtf8(QJsonDocument(codes).toJson(QJsonDocument::Compact)));
}

void RemoteControlServer::unpairPhone(const QString &code) {
    QVariantList phones = m_pairedPhones;
    phones.removeIf([&](const QVariant &phone) {
        if (phone.toMap().value("code") != code)
            return false;
        forgetBackupName(m_backupsDir, phone.toMap().value("name").toString());
        return true;
    });
    setPairedPhones(phones);
}

bool RemoteControlServer::acceptsCode(const QByteArray &code) const {
    if (code.isEmpty())
        return false;
    // Older phones send the code back as typed.
    if (code == m_code.toLatin1() || code == codeWithCheck().toLatin1())
        return true;
    return std::any_of(m_pairedPhones.cbegin(), m_pairedPhones.cend(), [&](const QVariant &phone) {
        return phone.toMap().value("code").toString().toLatin1() == code;
    });
}

void RemoteControlServer::regenerateCode() {
    setCode(randomCode());
}

namespace {
// Cut at 64 bytes on a character boundary.
QByteArray deviceNamePrefix(QByteArray name) {
    // Labels render tags as rich text, which could restyle the prompt or load an image.
    name.replace('<', "");
    qsizetype end = std::min<qsizetype>(64, name.size());
    while (end > 0 && end < name.size() && (quint8(name[end]) & 0xc0) == 0x80)
        --end;
    // The cut can leave a trailing space.
    return name.left(end).trimmed();
}

struct RequestHead {
    QByteArray method;
    QByteArray target;
    QByteArray authorization;
    QByteArray deviceName;
    QByteArray installId;
    QByteArray range;
    qsizetype contentLength = 0;
    bool complete = false;
};

RequestHead parseRequestHead(const QByteArray &header) {
    const QList<QByteArray> lines = header.split('\n');
    const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
    RequestHead head{requestLine.value(0), requestLine.value(1)};
    head.complete = requestLine.size() >= 2;
    for (const QByteArray &line : lines.mid(1)) {
        const qsizetype colon = line.indexOf(':');
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "authorization")
            head.authorization = value;
        else if (name == "x-device-name")
            head.deviceName = deviceNamePrefix(value);
        else if (name == "x-install-id")
            head.installId = value.toLower();
        else if (name == "content-length")
            head.contentLength = value.toLongLong();
        else if (name == "range")
            head.range = value;
    }
    return head;
}

qsizetype maxBodyBytes(const QByteArray &target) {
    if (target == "/api/backup")
        return kMaxBackupBytes;
    static const QList<QByteArray> longLists{"/api/likes", "/api/playlists", "/api/listens", "/api/handoff",
                                             "/api/queue/next"};
    return longLists.contains(target) ? kMaxSyncBytes : kMaxBodyBytes;
}

QByteArray httpReply(int status, const QByteArray &contentType, QByteArray body) {
    if (body.isEmpty())
        body = status == 200 ? QByteArray(R"({"ok":true})") : QByteArray(R"({"ok":false})");
    return "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status) + "\r\nContent-Type: " + contentType +
           "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}

// The phone's image loader and player can't send headers, so these take the code in the query.
QByteArray requestCode(const QByteArray &method, const QByteArray &path, const QUrl &url,
                       const QByteArray &authorization) {
    if (authorization.startsWith("Bearer "))
        return authorization.mid(7);
    const bool mediaRequest = method == "GET" && (path == "/api/artwork" || path == "/api/stream");
    return mediaRequest ? QUrlQuery(url).queryItemValue("code").toLatin1() : QByteArray();
}

// Check-ins, syncing and browsing happen while the phone plays itself.
bool controlsPlayback(const QByteArray &path) {
    return path == "/api/playback" || path == "/api/volume" || path == "/api/seek" || path.startsWith("/api/queue") ||
           path == "/api/library/play" || path == "/api/handoff";
}
} // namespace

void RemoteControlServer::serve(QTcpSocket *socket) {
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    auto *deadline = new QTimer(socket);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, socket, &QTcpSocket::abort);
    deadline->start(5000);
    connect(socket, &QTcpSocket::readyRead, socket, [this, socket, deadline, requestBytes = qsizetype(0)]() mutable {
        readRequest(socket, deadline, requestBytes);
    });
}

void RemoteControlServer::readRequest(QTcpSocket *socket, QTimer *deadline, qsizetype &requestBytes) {
    // Paired phones restart the deadline per chunk; others keep a fixed one, so a trickled body can't hold the socket.
    if (socket->bytesAvailable() < requestBytes) {
        if (socket->property("paired").toBool())
            deadline->start();
        return;
    }
    const QByteArray data = socket->peek(socket->bytesAvailable());
    const qsizetype headerEnd = data.indexOf("\r\n\r\n");
    if ((headerEnd < 0 ? data.size() : headerEnd) > kMaxHeaderBytes) {
        socket->abort();
        return;
    }
    if (headerEnd < 0)
        return;
    const RequestHead head = parseRequestHead(data.left(headerEnd));
    Response response{413, {}};
    const QHostAddress peer = socket->peerAddress();
    const bool bearer = head.authorization.startsWith("Bearer ");
    const QByteArray code = head.authorization.mid(7);
    // Pairing ignores the code.
    const bool pairing = QUrl(QString::fromLatin1(head.target)).path() == "/api/pair-request";
    const bool refused = !isLocalPeer(peer) || lockedOut(peer, pairing);
    const bool paired = bearer && !pairing && !refused && acceptsCode(code);
    const bool partial = data.size() - headerEnd - 4 < head.contentLength;
    const bool wrongCode = bearer && !pairing && !paired && guestFor(code).isEmpty();
    // Only paired phones may hold a large upload. Wrong codes are answered at once, or timing would tell them apart.
    if (refused || (!paired && (head.contentLength > kMaxBodyBytes || (wrongCode && partial)))) {
        response = respond(head.method, head.target, head.authorization, {}, peer, head.deviceName, head.installId);
    } else if (head.contentLength >= 0 && head.contentLength <= maxBodyBytes(head.target)) {
        requestBytes = headerEnd + 4 + head.contentLength;
        socket->setProperty("paired", paired);
        if (partial)
            return;
        response = head.complete
                       ? respond(head.method, head.target, head.authorization,
                                 data.mid(headerEnd + 4, head.contentLength), peer, head.deviceName, head.installId)
                       : Response{400, {}};
    }
    // One answer per connection; a pipelined request would land mid-response.
    disconnect(socket, &QTcpSocket::readyRead, socket, nullptr);
    connect(socket, &QTcpSocket::readyRead, socket, [socket] { socket->readAll(); });
    socket->readAll();
    if (!response.filePath.isEmpty()) {
        deadline->stop();
        streamFile(socket, response.filePath, response.contentType, head.range);
        return;
    }
    connect(socket, &QTcpSocket::bytesWritten, deadline, qOverload<>(&QTimer::start));
    socket->write(httpReply(response.status, response.contentType, response.body));
    socket->disconnectFromHost();
}

bool RemoteControlServer::lockedOut(const QHostAddress &peer, bool pairing) const {
    if (const auto failed = m_failedCodes.constFind(peer);
        failed != m_failedCodes.cend() && failed->lockedSince.isValid() && failed->lockedSince.elapsed() < kLockoutMs)
        return true;
    // Pairing has its own limit.
    return !pairing && m_recentFailures >= kMaxRecentFailures && m_failuresSince.elapsed() < kLockoutMs &&
           !m_knownPeers.contains(peer);
}

void RemoteControlServer::noteFailedCode(const QHostAddress &peer) {
    if (!m_failuresSince.isValid() || m_failuresSince.elapsed() >= kLockoutMs) {
        m_failuresSince.start();
        m_recentFailures = 0;
        m_failedCodes.removeIf([this](const auto &entry) { return !lockedOut(entry.key()); });
    }
    ++m_recentFailures;
    FailedCodes &failed = m_failedCodes[peer];
    if (++failed.attempts >= kMaxFailedAttempts) {
        failed.attempts = 0;
        failed.lockedSince.start();
    }
}

RemoteControlServer::Response RemoteControlServer::respond(const QByteArray &method, const QByteArray &target,
                                                           const QByteArray &authorization, const QByteArray &body,
                                                           const QHostAddress &peer, const QByteArray &deviceName,
                                                           const QByteArray &installId) {
    const QUrl url(QString::fromLatin1(target));
    const QByteArray path = url.path().toLatin1();
    if (!isLocalPeer(peer))
        return {403, {}};
    const bool pairing = path == "/api/pair-request";
    if (lockedOut(peer, pairing))
        return {429, {}};
    // Pairing needs no code: the person here allows or denies it.
    if (pairing)
        return answerPairRequest(method, url, body, peer);
    const QByteArray code = requestCode(method, path, url, authorization);
    if (const QString guest = guestFor(code); !guest.isEmpty()) {
        m_knownPeers.insert(peer);
        return answerGuest(method, url, body, guest);
    }
    if (!acceptsCode(code)) {
        noteFailedCode(peer);
        return {401, {}};
    }
    m_failedCodes.remove(peer);
    m_knownPeers.insert(peer);
    // Same-model phones send the same name, so a paired phone uses the name it got at pairing.
    QByteArray name = deviceName;
    for (const QVariant &phone : std::as_const(m_pairedPhones)) {
        if (phone.toMap().value("code").toString().toLatin1() == code) {
            name = phone.toMap().value("name").toString().toUtf8();
            break;
        }
    }
    if (path == "/api/backup")
        return answerBackup(method, body, name, QString::fromLatin1(installId));
    const bool control = controlsPlayback(path);
    if (control)
        noteController(name, method == "POST");

    if (method == "GET")
        return answerGet(url, name);
    if (method != "POST")
        return {404, {}};
    const QJsonObject request = QJsonDocument::fromJson(body).object();
    return control ? answerControl(path, request, name) : answerSync(path, request, body, name);
}

void RemoteControlServer::noteController(const QByteArray &deviceName, bool acted) {
    // The poll carrying a disconnect request doesn't name the phone again.
    if (deviceName.isEmpty() || disconnectRequestedFor(deviceName))
        return;
    const QString name = QString::fromUtf8(deviceName);
    if (!acted && !m_controllerName.isEmpty() && m_controllerName != name)
        return;
    m_controllerTimeout.start();
    if (m_controllerName != name) {
        m_controllerName = name;
        m_handoffToPhone = false;
        emit controllerChanged();
    }
}

RemoteControlServer::Response RemoteControlServer::startPairRequest(const QJsonObject &request,
                                                                    const QHostAddress &peer) {
    const QString name = QString::fromUtf8(deviceNamePrefix(request.value("name").toString().toUtf8()));
    const bool guest = request.value("guest").toBool();
    const bool compares = !guest && request.contains("commit");
    const QByteArray commit = bytesFromHex(request.value("commit"), 32);
    if (name.trimmed().isEmpty() || (compares && commit.isEmpty()))
        return {400, {}};
    if (guest && !m_partyMode)
        return {403, {}};
    bool isIpv4 = false;
    const quint32 ipv4 = peer.toIPv4Address(&isIpv4);
    const QString address = (isIpv4 ? QHostAddress(ipv4) : peer).toString();
    if (!m_declinedAddresses.value(address, QDeadlineTimer(0)).hasExpired())
        return {429, {}};
    if (!guest && pairingPaused())
        return {429, {}};
    // A pairing that can't be saved would stop working after a restart. Guests are only kept until then anyway.
    if (!guest && m_codesUnread)
        return {503, {}};
    if (!guest && !compares && (m_numberSeen || !m_allowsUnnumbered)) {
        // Anyone can ask, so the hint isn't repeated each time.
        if (!m_refusedSince.isValid() || m_refusedSince.elapsed() >= 60 * 1000) {
            m_refusedSince.start();
            emit unnumberedRefused();
        }
        return {426, {}};
    }
    if (!m_pairingRequestId.isEmpty()) {
        // A phone with a number replaces one without, which may only be blocking it.
        if (!compares || m_pairingRequestGuest || !m_pairingNumber.isEmpty() || pairingRequest().isEmpty())
            return {409, {}};
        emit pairingReplaced(m_pairingRequestName);
    }
    m_pairingRequestGuest = guest;
    m_pairingAddress = address;
    m_pairingRequestId = QString::number(QRandomGenerator::system()->generate64(), 16) +
                         QString::number(QRandomGenerator::system()->generate64(), 16);
    m_pairingRequestName = name.trimmed();
    m_pairingAnswer = PairingAnswer::Waiting;
    m_pairingNumber.clear();
    // The person's minute starts with the prompt.
    m_pairingTimeout.start((compares ? 15 : 60) * 1000);
    QJsonObject answer{{"id", m_pairingRequestId}};
    if (compares) {
        quint32 random[4];
        QRandomGenerator::system()->fillRange(random); // flawfinder: ignore
        m_pairingCommit = commit;
        m_pairingNonce = QByteArray(reinterpret_cast<const char *>(random), sizeof(random));
        answer.insert("nonce", QString::fromLatin1(m_pairingNonce.toHex()));
    }
    emit pairingRequestChanged();
    return {200, QJsonDocument(answer).toJson(QJsonDocument::Compact)};
}

// Both sides have committed their random bytes, so no one in between can search for a match.
RemoteControlServer::Response RemoteControlServer::revealPairRequest(const QJsonObject &request) {
    if (m_pairingRequestId.isEmpty() || request.value("id").toString() != m_pairingRequestId)
        return {404, {}};
    if (m_pairingCommit.isEmpty() || m_pairingAnswer != PairingAnswer::Waiting)
        return {400, {}};
    const QByteArray phoneBytes = bytesFromHex(request.value("reveal"), 16);
    const bool matches =
        !phoneBytes.isEmpty() && QCryptographicHash::hash(phoneBytes, QCryptographicHash::Sha256) == m_pairingCommit;
    m_pairingCommit.clear();
    if (!matches) {
        m_pairingTimeout.stop();
        m_pairingRequestId.clear();
        m_pairingRequestName.clear();
        noteAbandonedPairing();
        return {400, {}};
    }
    m_pairingNumber = matchingNumber(m_fingerprint, phoneBytes, m_pairingNonce);
    m_pairingTimeout.start(60 * 1000);
    emit pairingRequestChanged();
    return {200, {}};
}

RemoteControlServer::Response RemoteControlServer::answerPairRequest(const QByteArray &method, const QUrl &url,
                                                                     const QByteArray &body, const QHostAddress &peer) {
    if (method == "POST") {
        const QJsonObject request = QJsonDocument::fromJson(body).object();
        return request.contains("reveal") ? revealPairRequest(request) : startPairRequest(request, peer);
    }
    if (m_pairingRequestId.isEmpty() || QUrlQuery(url).queryItemValue("id") != m_pairingRequestId)
        return {404, {}};
    if (m_pairingAnswer == PairingAnswer::Waiting)
        return {200, R"({"status":"waiting"})"};
    const bool allowed = m_pairingAnswer == PairingAnswer::Allowed && (!m_pairingRequestGuest || m_partyMode);
    const QString phoneCode = allowed ? randomCode() : QString();
    // Same-model phones share a name, and guest names keep songs apart.
    const auto unusedName = [this](const QVariantList &taken) {
        QString name = m_pairingRequestName;
        for (int n = 2; std::any_of(taken.cbegin(), taken.cend(),
                                    [&](const QVariant &entry) { return entry.toMap().value("name") == name; });
             ++n)
            name = QStringLiteral("%1 %2").arg(m_pairingRequestName).arg(n);
        return name;
    };
    if (allowed && m_pairingRequestGuest) {
        m_partyGuests.append(QVariantMap{{"name", unusedName(m_partyGuests)}, {"code", phoneCode}});
        emit partyChanged();
    } else if (allowed) {
        setPairedPhones(m_pairedPhones +
                        QVariantList{QVariantMap{{"name", unusedName(m_pairedPhones)}, {"code", phoneCode}}});
        if (!m_numberSeen && !m_pairingNumber.isEmpty()) {
            m_numberSeen = true;
            emit pairingNumberSeenChanged();
        }
    }
    m_pairingTimeout.stop();
    m_pairingRequestId.clear();
    m_pairingRequestName.clear();
    m_pairingCommit.clear();
    m_pairingAnswer = PairingAnswer::Waiting;
    m_pairingRequestGuest = false;
    return {200, QJsonDocument(allowed ? QJsonObject{{"status", "allowed"}, {"code", phoneCode}}
                                       : QJsonObject{{"status", "denied"}})
                     .toJson(QJsonDocument::Compact)};
}

RemoteControlServer::Response RemoteControlServer::answerGet(const QUrl &url, const QByteArray &deviceName) {
    const QByteArray path = url.path().toLatin1();
    if (path == "/api/playback")
        return {200, QJsonDocument(status(deviceName)).toJson(QJsonDocument::Compact)};
    if (path == "/api/library")
        return libraryPage(QUrlQuery(url));
    if (path == "/api/stream" || path == "/api/artwork")
        return answerMedia(path, QUrlQuery(url));
    if (path == "/api/queue") {
        const int count = QUrlQuery(url).queryItemValue("count").toInt();
        emit upNextNeeded(count > 0 ? qMin(count, kMostUpNext) : kUpNextShown);
        QJsonArray tracks;
        m_blankQueueCovers.clear();
        for (const QVariant &item : m_upNext) {
            const QVariantMap track = item.toMap();
            const QString key = artworkKeyFor(track);
            if (key.isEmpty())
                m_blankQueueCovers.insert(track.value("filePath").toString());
            tracks.append(QJsonObject{{"index", track.value("index").toInt()},
                                      {"title", track.value("title").toString()},
                                      {"artist", track.value("artist").toString()},
                                      {"durationMs", track.value("durationMs").toLongLong()},
                                      {"artworkKey", key}});
        }
        return {200, QJsonDocument(QJsonObject{{"tracks", tracks}}).toJson(QJsonDocument::Compact)};
    }
    if (path == "/api/likes")
        return likesSnapshot();
    if (path == "/api/listens") {
        const qint64 since = QUrlQuery(url).queryItemValue("since").toLongLong();
        return {200, QJsonDocument(m_library->listensForPhone(since)).toJson(QJsonDocument::Compact)};
    }
    if (path == "/api/playlists")
        return playlistsForPhone();
    return {404, {}};
}

RemoteControlServer::Response RemoteControlServer::answerBackup(const QByteArray &method, const QByteArray &body,
                                                                const QByteArray &deviceName,
                                                                const QString &installId) {
    if (!installId.isEmpty() && !isInstallId(installId))
        return {400, {}};
    const QString name = QString::fromUtf8(deviceName);
    if (method == "GET") {
        QFile file(backupToRestore(m_backupsDir, installId, name, phoneBackupFilePath()));
        if (!file.open(QIODevice::ReadOnly))
            return {404, {}};
        return {200, file.readAll()};
    }
    if (method != "POST")
        return {404, {}};
    if (QJsonDocument::fromJson(body).object().isEmpty())
        return {400, {}};
    if (!saveBackupFor(m_backupsDir, installId, name, body, phoneBackupFilePath())) {
        qWarning() << "Could not save the phone backup";
        return {500, {}};
    }
    return {200, {}};
}

// A server song's cover is the computer's copy, fetched on the first ask.
QString RemoteControlServer::coverFile(const QVariantMap &track) const {
    const QString picked = artworkPath(track);
    const QString filePath = track.value("filePath").toString();
    if (!picked.isEmpty() || !m_coverLookup || !(filePath.startsWith("jellyfin:") || filePath.startsWith("subsonic:")))
        return picked;
    return QUrl(m_coverLookup(filePath)).toLocalFile();
}

// The phone asks for the queue again only when its revision changes, so a row sent without its cover is asked for
// once that cover arrives.
void RemoteControlServer::coversArrived() {
    for (const QVariant &item : std::as_const(m_upNext)) {
        const QVariantMap track = item.toMap();
        if (m_blankQueueCovers.contains(track.value("filePath").toString()) && !artworkKeyFor(track).isEmpty()) {
            m_blankQueueCovers.clear();
            ++m_queueCoverRevision;
            return;
        }
    }
}

// A server song has no key until its cover is here, so the phone asks again once it is.
QString RemoteControlServer::artworkKeyFor(const QVariantMap &track) const {
    const QString filePath = track.value("filePath").toString();
    if ((filePath.startsWith("jellyfin:") || filePath.startsWith("subsonic:")) && coverFile(track).isEmpty())
        return {};
    return artworkKey(track);
}

RemoteControlServer::Response RemoteControlServer::answerMedia(const QByteArray &path, const QUrlQuery &query) {
    if (path == "/api/stream") {
        const QString file = libraryTrack(query.queryItemValue("id")).value("filePath").toString();
        if (file.isEmpty() || !QFileInfo::exists(file))
            return {404, {}};
        Response response{200, {}, audioContentType(file)};
        response.filePath = file;
        return response;
    }
    QString imagePath;
    if (query.hasQueryItem("id")) {
        imagePath = coverFile(libraryTrack(query.queryItemValue("id")));
    } else {
        const auto hasKey = [&, key = query.queryItemValue("key")](const QVariant &track) {
            return artworkKeyFor(track.toMap()) == key;
        };
        const QVariantMap playing = m_player->currentTrack();
        if (hasKey(playing)) {
            imagePath = coverFile(playing);
        } else {
            auto track = std::find_if(m_upNext.cbegin(), m_upNext.cend(), hasKey);
            // Another request may have shortened the list since this phone read it.
            if (track == m_upNext.cend()) {
                emit upNextNeeded(kMostUpNext);
                track = std::find_if(m_upNext.cbegin(), m_upNext.cend(), hasKey);
            }
            if (track != m_upNext.cend())
                imagePath = coverFile(track->toMap());
        }
    }
    QFile file(imagePath);
    if (!file.open(QIODevice::ReadOnly))
        return {404, {}};
    return {200, file.readAll(), file.fileName().endsWith(".png") ? "image/png" : "image/jpeg"};
}

RemoteControlServer::Response RemoteControlServer::answerControl(const QByteArray &path, const QJsonObject &request,
                                                                 const QByteArray &deviceName) {
    if (path == "/api/playback") {
        static const QHash<QString, void (RemoteControlServer::*)()> actions = {
            {"play", &RemoteControlServer::playRequested},
            {"pause", &RemoteControlServer::pauseRequested},
            {"next", &RemoteControlServer::nextRequested},
            {"previous", &RemoteControlServer::previousRequested},
            {"toggle_shuffle", &RemoteControlServer::shuffleToggleRequested},
            {"cycle_repeat", &RemoteControlServer::repeatCycleRequested}};
        const auto action = actions.value(request.value("action").toString());
        if (!action)
            return {400, {}};
        (this->*action)();
        return {200, {}};
    }
    if (path == "/api/volume" && request.contains("percent")) {
        emit volumeRequested(qBound(0, request.value("percent").toInt(), 100) / 100.0);
        return {200, {}};
    }
    if (path == "/api/seek" && request.contains("positionMs")) {
        emit seekRequested(qMax<qint64>(0, request.value("positionMs").toInteger()));
        return {200, {}};
    }
    if (path == "/api/handoff" && request.value("tracks").isArray())
        return startHandoff(request, deviceName);
    if (path == "/api/library/play")
        return playFromLibrary(request);
    return answerQueue(path, request);
}

RemoteControlServer::Response RemoteControlServer::playFromLibrary(const QJsonObject &request) {
    QVariantList tracks;
    for (const QJsonValue &id : request.value("ids").toArray()) {
        const QVariantMap track = libraryTrack(id.toString());
        if (!track.isEmpty())
            tracks.append(track);
    }
    if (tracks.isEmpty())
        return {400, {}};
    m_player->requestPlayback(tracks, qBound(0, request.value("index").toInt(), int(tracks.size()) - 1));
    return {200, {}};
}

RemoteControlServer::Response RemoteControlServer::queueSongs(const QJsonObject &request) {
    // Older phones send one song, without a list.
    const QJsonArray wanted =
        request.value("tracks").isArray() ? request.value("tracks").toArray() : QJsonArray{request};
    if (wanted.isEmpty() || wanted.at(0).toObject().value("title").toString().isEmpty())
        return {400, {}};
    QHash<QString, QVariant> byKey;
    if (m_player->currentTrack().value("format").toString() != u"STREAM") {
        for (const QVariant &track : likeableTracks()) {
            const QString key = LibraryController::matchKey(track.toMap());
            if (!byKey.contains(key))
                byKey.insert(key, track);
        }
    }
    QVariantList tracks;
    for (const QJsonValue &song : wanted) {
        const auto match = byKey.constFind(LibraryController::matchKey(song.toObject().toVariantMap()));
        if (match != byKey.cend())
            tracks.append(*match);
    }
    if (!tracks.isEmpty())
        emit queueSongsRequested(tracks, !request.value("last").toBool());
    return {200, QJsonDocument(QJsonObject{{"queued", tracks.size()}}).toJson(QJsonDocument::Compact)};
}

RemoteControlServer::Response RemoteControlServer::answerQueue(const QByteArray &path, const QJsonObject &request) {
    if (path == "/api/queue/next") {
        return queueSongs(request);
    }
    if (path == "/api/queue/move" && request.contains("from") && request.contains("to")) {
        emit queueMoveRequested(request.value("from").toInt(), request.value("to").toInt());
        return {200, {}};
    }
    if (path == "/api/queue/remove" && request.contains("index")) {
        emit queueRemoveRequested(request.value("index").toInt());
        return {200, {}};
    }
    if (path == "/api/queue" && request.contains("index")) {
        emit queueTrackRequested(request.value("index").toInt());
        return {200, {}};
    }
    return {404, {}};
}

RemoteControlServer::Response RemoteControlServer::answerSync(const QByteArray &path, const QJsonObject &request,
                                                              const QByteArray &body, const QByteArray &deviceName) {
    if (path == "/api/phone-state")
        return updatePhoneState(request, deviceName);
    if (path == "/api/likes")
        return applyPhoneLikes(request);
    if (path == "/api/listens")
        return savePhoneListens(request);
    if (path == "/api/playlists")
        return savePhonePlaylist(request);
    return {404, {}};
}

RemoteControlServer::Response RemoteControlServer::libraryPage(const QUrlQuery &query) const {
    const QString search = query.queryItemValue("q").trimmed();
    const int offset = qMax(0, query.queryItemValue("offset").toInt());
    const int limit = qBound(1, query.hasQueryItem("limit") ? query.queryItemValue("limit").toInt() : 100, 500);
    QJsonArray page;
    int total = 0;
    for (const QVariant &value : m_library->playbackTracks()) {
        const QVariantMap track = value.toMap();
        const QString title = track.value("title").toString();
        const QString artist = track.value("artist").toString();
        const QString album = track.value("album").toString();
        if (!search.isEmpty() && !title.contains(search, Qt::CaseInsensitive) &&
            !artist.contains(search, Qt::CaseInsensitive) && !album.contains(search, Qt::CaseInsensitive))
            continue;
        if (total >= offset && page.size() < limit)
            page.append(QJsonObject{{"id", libraryId(track)},
                                    {"title", title.isEmpty() ? track.value("fileName").toString() : title},
                                    {"artist", artist},
                                    {"album", album},
                                    {"durationMs", track.value("durationSeconds").toLongLong() * 1000}});
        ++total;
    }
    return {200, QJsonDocument(QJsonObject{{"total", total}, {"tracks", page}}).toJson(QJsonDocument::Compact)};
}

QVariantList RemoteControlServer::likeableTracks() const {
    return m_library->playbackTracks() + m_serverTracks;
}

// Favourites keep server paths as stored or as QML's normalizedPlaylistPath() keys them.
static QString likePath(const QString &path) {
    return path.trimmed().replace(u'\\', u'/').toLower();
}

// Kept while the song stays liked, so it still counts after a restart with its server out of reach. Forgotten only
// when favourites change, as a server song list can arrive before they've loaded.
void RemoteControlServer::rememberLikedServerKeys(bool forgetUnliked) {
    QSet<QString> favorites;
    for (const QString &path : std::as_const(m_favoritePaths))
        favorites.insert(likePath(path));
    QVariantMap keys;
    for (auto it = m_likedServerKeys.cbegin(); it != m_likedServerKeys.cend(); ++it)
        if (!forgetUnliked || favorites.contains(it.key()))
            keys.insert(it.key(), it.value());
    for (const QVariant &value : std::as_const(m_serverTracks)) {
        const QVariantMap track = value.toMap();
        const QString path = likePath(track.value("filePath").toString());
        if (favorites.contains(path) && !track.value("title").toString().isEmpty() &&
            !track.value("artist").toString().isEmpty())
            keys.insert(path, track.value("title").toString().trimmed() + QChar(0x1f) +
                                  track.value("artist").toString().trimmed());
    }
    if (keys != m_likedServerKeys) {
        m_likedServerKeys = keys;
        emit likedServerKeysChanged();
    }
}

QStringList RemoteControlServer::hiddenLikedPaths(const QSet<QString> &keys) const {
    QSet<QString> loaded;
    for (const QVariant &value : m_serverTracks)
        loaded.insert(likePath(value.toMap().value("filePath").toString()));
    QStringList paths;
    for (const QString &path : m_favoritePaths)
        if (!loaded.contains(likePath(path)) &&
            keys.contains(m_likedServerKeys.value(likePath(path)).toString().toLower()))
            paths.append(path);
    return paths;
}

QVariantMap RemoteControlServer::likedServerSong(const QString &path) const {
    const QString song = m_likedServerKeys.value(likePath(path)).toString();
    if (song.isEmpty())
        return {};
    return {{"filePath", path}, {"title", song.section(QChar(0x1f), 0, 0)}, {"artist", song.section(QChar(0x1f), 1)}};
}

QStringList RemoteControlServer::hiddenLikedCopies(const QVariantList &tracks) const {
    QSet<QString> keys;
    for (const QVariant &value : tracks) {
        const QVariantMap track = value.toMap();
        if (!track.value("title").toString().isEmpty() &&
            !LibraryController::noRealArtist(track.value("artist").toString()))
            keys.insert(LibraryController::matchKey(track));
    }
    return hiddenLikedPaths(keys);
}

// A song counts as liked when any copy of it is, so a liked server copy isn't unliked through a local one.
RemoteControlServer::Response RemoteControlServer::likesSnapshot() const {
    QSet<QString> libraryKeys;
    for (const QVariant &track : likeableTracks())
        libraryKeys.insert(LibraryController::matchKey(track.toMap()));
    QSet<QString> likedKeys;
    for (const QVariant &track :
         m_library->tracksForPaths(QVariantList(m_favoritePaths.cbegin(), m_favoritePaths.cend())))
        if (!track.toMap().isEmpty())
            likedKeys.insert(LibraryController::matchKey(track.toMap()));
    // As QML's isFavorite() matches a server path: as stored, or as normalizedPlaylistPath() keys it.
    QSet<QString> favorites(m_favoritePaths.cbegin(), m_favoritePaths.cend());
    for (const QVariant &value : m_serverTracks) {
        const QString path = value.toMap().value("filePath").toString();
        if (!path.isEmpty() && (favorites.remove(path) | favorites.remove(likePath(path))))
            likedKeys.insert(LibraryController::matchKey(value.toMap()));
    }
    // Hidden by Offline Blackout, still loading, or gone from its server: liked as last seen, so neither it nor its
    // other copies read as unliked. One never seen can't be matched.
    for (const QString &path : std::as_const(favorites)) {
        const QString key = m_likedServerKeys.value(likePath(path)).toString().toLower();
        if (!key.isEmpty()) {
            libraryKeys.insert(key);
            likedKeys.insert(key);
        }
    }
    // Left out both ways, so the phone leaves their likes alone rather than share one across untagged namesakes.
    libraryKeys.removeIf([](const QString &key) { return !realArtistKey(key); });
    likedKeys.removeIf([](const QString &key) { return !realArtistKey(key); });
    const QJsonObject likes{{"library", QJsonArray::fromStringList(libraryKeys.values())},
                            {"liked", QJsonArray::fromStringList(likedKeys.values())},
                            {"revision", m_likesRevision}};
    return {200, QJsonDocument(likes).toJson(QJsonDocument::Compact)};
}

RemoteControlServer::Response RemoteControlServer::playlistsForPhone() const {
    QJsonArray playlists;
    for (const QVariant &value : m_playlists) {
        const QVariantMap playlist = value.toMap();
        QJsonArray tracks;
        for (const QVariant &track : m_library->tracksForPaths(playlist.value("trackPaths").toList())) {
            const QVariantMap found = track.toMap();
            if (!found.isEmpty())
                tracks.append(QJsonObject{{"title", found.value("title").toString()},
                                          {"artist", found.value("artist").toString()}});
        }
        playlists.append(QJsonObject{{"name", playlist.value("name").toString()}, {"tracks", tracks}});
    }
    return {200, QJsonDocument(QJsonObject{{"playlists", playlists}}).toJson(QJsonDocument::Compact)};
}

RemoteControlServer::Response RemoteControlServer::updatePhoneState(const QJsonObject &request,
                                                                    const QByteArray &deviceName) {
    const QString title = request.value("title").toString();
    const QString artist = request.value("artist").toString();
    QVariantMap playback;
    if (!title.isEmpty()) {
        const QByteArray cover = QByteArray::fromBase64(request.value("artwork").toString().toLatin1());
        const bool sameSong = m_phonePlayback.value("title") == title && m_phonePlayback.value("artist") == artist;
        QString filePath = m_phonePlayback.value("filePath").toString();
        if (!sameSong) {
            filePath.clear();
            const QString key = LibraryController::matchKey({{"title", title}, {"artist", artist}});
            for (const QVariant &value : m_library->playbackTracks()) {
                if (LibraryController::matchKey(value.toMap()) == key) {
                    filePath = value.toMap().value("filePath").toString();
                    break;
                }
            }
        }
        const QString artwork = cover.startsWith("\xFF\xD8")
                                    ? "data:image/jpeg;base64," + QString::fromLatin1(cover.toBase64())
                                : sameSong ? m_phonePlayback.value("artwork").toString()
                                           : QString();
        playback = {{"name", QString::fromUtf8(deviceName)},
                    {"title", title},
                    {"artist", artist},
                    {"isPlaying", request.value("isPlaying").toBool()},
                    {"positionMs", request.value("positionMs").toDouble()},
                    {"durationMs", request.value("durationMs").toDouble()},
                    {"volumePercent", request.value("volumePercent").toInt(-1)},
                    {"updatedAt", QDateTime::currentMSecsSinceEpoch()},
                    {"artwork", artwork},
                    {"filePath", filePath}};
    }
    // The shown phone stays until quiet or another plays; controls here act on it alone.
    const bool leaving = takeDisconnectRequest(deviceName);
    if (leaving)
        playback.clear();
    const bool shownPhone =
        !leaving && (m_phonePlayback.isEmpty() || m_phonePlayback.value("name") == QString::fromUtf8(deviceName));
    // Not while a pause waits for the shown phone.
    const bool takesOver = !leaving && !shownPhone && playback.value("isPlaying").toBool() &&
                           !m_phonePlayback.value("isPlaying").toBool() && !m_phoneCommands.contains("pause");
    if (takesOver) {
        m_phoneCommands.clear();
        m_phonePlayNext = {};
    }
    const bool shown = shownPhone || takesOver;
    QStringList commands = shown ? std::exchange(m_phoneCommands, {}) : QStringList();
    // Taken before the phone runs its commands, so their shown effect stays. Volume holds across songs, the rest don't.
    if (!playback.isEmpty()) {
        const bool sameSong = playback.value("title") == m_phonePlayback.value("title") &&
                              playback.value("artist") == m_phonePlayback.value("artist");
        for (const QString &command : std::as_const(commands)) {
            const QString kind = settledKind(command);
            QStringList kept;
            if (kind == "volume")
                kept = {"volumePercent"};
            else if (sameSong && kind == "play")
                kept = {"isPlaying", "positionMs", "updatedAt"};
            // A seek while paused counts from this check-in.
            else if (sameSong && kind == "seek")
                kept = m_phonePlayback.value("isPlaying").toBool() ? QStringList{"positionMs", "updatedAt"}
                                                                   : QStringList{"positionMs"};
            for (const QString &key : std::as_const(kept))
                playback[key] = m_phonePlayback.value(key);
        }
    }
    if (leaving)
        commands = {"disconnect"};
    if (m_lookSyncEnabled)
        takePhoneLook(request.value("look").toObject());
    if (shown) {
        // A paused phone checks in only every 30 seconds.
        if (playback.isEmpty())
            m_phoneTimeout.stop();
        else
            m_phoneTimeout.start(playback.value("isPlaying").toBool() ? 12 * 1000 : 75 * 1000);
        if (playback != m_phonePlayback) {
            m_phonePlayback = playback;
            emit phonePlaybackChanged();
        }
    }
    const QJsonObject reply{
        {"ok", true},
        {"commands", QJsonArray::fromStringList(commands)},
        {"playNext", shown ? std::exchange(m_phonePlayNext, {}) : QJsonArray()},
        {"likesRevision", m_likesRevision},
        {"needsArtwork", shown && !playback.isEmpty() && playback.value("artwork").toString().isEmpty()}};
    if (!m_lookSyncEnabled)
        return {200, QJsonDocument(reply).toJson(QJsonDocument::Compact)};
    QJsonObject withLook = reply;
    withLook.insert("look", QJsonObject::fromVariantMap(m_look));
    return {200, QJsonDocument(withLook).toJson(QJsonDocument::Compact)};
}

void RemoteControlServer::takePhoneLook(const QJsonObject &phoneLook) {
    const qint64 changedAt = phoneLook.value("changedAt").toInteger();
    if (changedAt <= m_look.value("changedAt").toLongLong())
        return;
    static const QStringList themes{"system", "black", "dark", "light"};
    static const QStringList accents{"recordRed", "amber", "cyan", "emerald", "magenta", "silver"};
    // Anchored, as "$" also matches before a trailing newline.
    static const QRegularExpression hexColor(QRegularExpression::anchoredPattern("#[0-9A-Fa-f]{6}"));
    const QString theme = phoneLook.value("theme").toString();
    const QString accent = phoneLook.value("accent").toString();
    const QString customColor = phoneLook.value("customColor").toString();
    const bool takesTheme = themes.contains(theme);
    const bool takesCustom = accent == "custom" && hexColor.match(customColor).hasMatch();
    // A look with nothing usable leaves the time alone.
    if (!takesTheme && !accents.contains(accent) && !takesCustom)
        return;
    // Phones omit accents this computer lacks.
    if (takesTheme)
        m_look["theme"] = theme;
    if (accents.contains(accent) || takesCustom)
        m_look["accent"] = accent;
    if (takesCustom)
        m_look["customColor"] = customColor;
    m_look["changedAt"] = changedAt;
    emit lookChanged();
}

RemoteControlServer::Response RemoteControlServer::startHandoff(const QJsonObject &request,
                                                                const QByteArray &deviceName) {
    // The phone plays it itself when this computer lacks it.
    const QJsonArray tracks = request.value("tracks").toArray();
    const QString wanted =
        LibraryController::matchKey(tracks.at(request.value("index").toInt()).toObject().toVariantMap());
    const QVariantList library = m_library->playbackTracks();
    const bool played = std::any_of(library.cbegin(), library.cend(), [&](const QVariant &track) {
        return LibraryController::matchKey(track.toMap()) == wanted;
    });
    // The phone stops when it hands over.
    if (played && m_phonePlayback.value("name") == QString::fromUtf8(deviceName))
        forgetPhonePlayback();
    emit handoffRequested(tracks.toVariantList(), request.value("index").toInt(),
                          qMax<qint64>(0, request.value("positionMs").toInteger()), request.value("playing").toBool());
    return {200, QJsonDocument(QJsonObject{{"played", played}}).toJson(QJsonDocument::Compact)};
}

RemoteControlServer::Response RemoteControlServer::applyPhoneLikes(const QJsonObject &request) {
    if (!request.value("like").isArray() || !request.value("unlike").isArray())
        return {400, {}};
    const auto keys = [&](const char *name) {
        QSet<QString> set;
        for (const QJsonValue &key : request.value(name).toArray())
            if (realArtistKey(key.toString()))
                set.insert(key.toString());
        return set;
    };
    const QSet<QString> like = keys("like");
    const QSet<QString> unlike = keys("unlike");
    QStringList likePaths;
    QStringList unlikePaths;
    for (const QVariant &value : likeableTracks()) {
        const QVariantMap track = value.toMap();
        const QString key = LibraryController::matchKey(track);
        if (like.contains(key))
            likePaths.append(track.value("filePath").toString());
        else if (unlike.contains(key))
            unlikePaths.append(track.value("filePath").toString());
    }
    unlikePaths += hiddenLikedPaths(unlike);
    emit likesChangeRequested(likePaths, unlikePaths);
    return {200, {}};
}

RemoteControlServer::Response RemoteControlServer::savePhoneListens(const QJsonObject &request) {
    if (!request.value("listens").isArray())
        return {400, {}};
    const QHash<QString, QString> pathByKey = libraryPathsByKey();
    QList<QJsonObject> listens;
    for (const QJsonValue &value : request.value("listens").toArray()) {
        const QJsonObject listen = value.toObject();
        // Only a month's total may be untitled.
        if ((listen.value("title").toString().isEmpty() && !listen.value("plays").isDouble()) ||
            listen.value("at").toInteger() <= 0 || listen.value("ms").toInteger() <= 0)
            continue;
        QJsonObject entry{{"at", listen.value("at").toInteger()},
                          {"path", pathByKey.value(LibraryController::matchKey(listen.toVariantMap()))},
                          {"title", listen.value("title").toString()},
                          {"artist", listen.value("artist").toString()},
                          {"album", listen.value("album").toString()},
                          {"genre", listen.value("genre").toString()},
                          {"ms", listen.value("ms").toInteger()}};
        if (!listen.value("counted").toBool(true))
            entry.insert("counted", false);
        if (listen.value("plays").isDouble())
            entry.insert("plays", qMax(1, listen.value("plays").toInt()));
        // Imports are timed at their start, as here.
        if (listen.value("imported").toBool())
            entry.insert("imported", true);
        listens.append(entry);
    }
    return {m_library->appendPhoneListens(listens) ? 200 : 500, {}};
}

RemoteControlServer::Response RemoteControlServer::savePhonePlaylist(const QJsonObject &request) {
    const QString name = request.value("name").toString().trimmed();
    if (name.isEmpty() || !request.value("tracks").isArray())
        return {400, {}};
    const QHash<QString, QString> pathByKey = libraryPathsByKey();
    const QJsonArray tracks = request.value("tracks").toArray();
    QStringList trackPaths;
    for (const QJsonValue &track : tracks) {
        const QString path = pathByKey.value(LibraryController::matchKey(track.toObject().toVariantMap()));
        if (!path.isEmpty() && !trackPaths.contains(path))
            trackPaths.append(path);
    }
    emit playlistReceived(name, trackPaths, tracks.size());
    return {200, QJsonDocument(QJsonObject{{"ok", true}, {"matched", trackPaths.size()}, {"total", tracks.size()}})
                     .toJson(QJsonDocument::Compact)};
}

QVariantMap RemoteControlServer::libraryTrack(const QString &id) const {
    if (m_tracksById.isEmpty()) {
        for (const QVariant &value : m_library->playbackTracks()) {
            const QVariantMap track = value.toMap();
            m_tracksById.insert(libraryId(track), track);
        }
    }
    return m_tracksById.value(id);
}

QHash<QString, QString> RemoteControlServer::libraryPathsByKey() const {
    QHash<QString, QString> pathByKey;
    for (const QVariant &value : m_library->playbackTracks()) {
        const QVariantMap track = value.toMap();
        pathByKey.insert(LibraryController::matchKey(track), track.value("filePath").toString());
    }
    return pathByKey;
}

QByteArray RemoteControlServer::discoveryReply(const QByteArray &datagram, const QHostAddress &peer) const {
    if (datagram != kDiscoveryProbe || !isLocalPeer(peer) || !m_server.isListening())
        return {};
    return QJsonDocument(QJsonObject{{"name", computerName()}, {"port", m_server.serverPort()}})
        .toJson(QJsonDocument::Compact);
}

QJsonObject RemoteControlServer::status(const QByteArray &deviceName) {
    const QVariantMap track = m_player->currentTrack();
    const QString title = track.value("title").toString();
    const bool inControl = QString::fromUtf8(deviceName) == m_controllerName;
    return {
        {"isPlaying", m_player->isPlaying()},
        {"trackTitle", title.isEmpty() ? track.value("fileName").toString() : title},
        {"trackArtist", track.value("artist").toString()},
        {"positionMs", m_player->position()},
        {"durationMs", m_player->duration()},
        {"volumePercent", int(std::lround(m_player->volume() * 100))},
        {"shuffleEnabled", m_player->shuffleEnabled()},
        {"repeatMode", m_repeatMode},
        // Both only go up, so the sum changes whenever either does.
        {"queueRevision", m_queueRevision + m_queueCoverRevision},
        {"artworkKey", artworkKeyFor(track)},
        {"deviceName", computerName()},
        {"handoffRequested", inControl && std::exchange(m_handoffToPhone, false)},
        {"disconnectRequested", takeDisconnectRequest(deviceName)},
        {"syncRequested", (inControl || m_controllerName.isEmpty()) && std::exchange(m_syncRequested, false)},
    };
}

namespace {
QJsonObject jsonOf(const QByteArray &body) {
    return QJsonDocument::fromJson(body).object();
}
} // namespace

bool RemoteControlServer::selfCheck() {
    // Each group starts its own server, so leftovers can't hide failures.
    SelfCheck check("Remote control");
    check.expect(checkRequests(), "requests");
    check.expect(maxBodyBytes("/api/backup") == 64 * 1024 * 1024 && maxBodyBytes("/api/listens") == 16 * 1024 * 1024 &&
                     maxBodyBytes("/api/handoff") == 16 * 1024 * 1024 && maxBodyBytes("/api/play") == 64 * 1024,
                 "takes a phone backup of a long listening record");
    check.expect(checkPhone(), "phone");
    check.expect(deviceNamePrefix(QByteArray(63, 'a') + "\xc3\xa9") == QByteArray(63, 'a'),
                 "cuts a long phone name between characters");
    check.expect(checkPairing(), "pairing");
    check.expect(checkLibraryData(), "library data");
    check.expect(checkConnections(), "connections");
    check.expect(checkParty(), "party");
    return check.passed();
}

bool RemoteControlServer::checkRequests() {
    PlayerController player;
    LibraryController library;
    RemoteControlServer remote(&player, &library);
    remote.setCode("ABC234");
    const QHostAddress lan("192.168.1.20");
    const QByteArray auth = "Bearer ABC234";
    SelfCheck check("Remote control requests");
    int nextCount = 0;
    double volume = -1;
    connect(&remote, &RemoteControlServer::nextRequested, [&] { ++nextCount; });
    connect(&remote, &RemoteControlServer::volumeRequested, [&](double value) { volume = value; });

    check.expect(remote.respond("GET", "/api/playback", auth, {}, QHostAddress("8.8.8.8")).status == 403,
                 "rejects a peer outside the network");
    check.expect(remote.respond("GET", "/api/playback", "Bearer XYZ999", {}, lan).status == 401,
                 "rejects a wrong code");
    const Response status = remote.respond("GET", "/api/playback", auth, {}, lan);
    const QJsonObject payload = jsonOf(status.body);
    // Android's DevicePlaybackStatus has no defaults.
    const QStringList statusFields = {"isPlaying",  "trackTitle",    "trackArtist",    "positionMs",
                                      "durationMs", "volumePercent", "shuffleEnabled", "repeatMode"};
    check.expect(status.status == 200, "reports status");
    check.expect(std::all_of(statusFields.begin(), statusFields.end(),
                             [&](const QString &field) { return payload.contains(field); }),
                 "reports every status field");
    remote.setProperty("queueRevision", 3);
    check.expect(jsonOf(remote.respond("GET", "/api/playback", auth, {}, lan).body).value("queueRevision") == 3,
                 "tells the phone when the queue changed");
    check.expect(remote.respond("POST", "/api/playback", auth, R"({"action":"next"})", lan).status == 200,
                 "accepts next");
    check.expect(nextCount == 1, "routes next");
    check.expect(remote.respond("POST", "/api/volume", auth, R"({"percent":140})", lan).status == 200,
                 "accepts volume");
    check.expect(volume == 1.0, "clamps volume");
    check.expect(remote.respond("POST", "/api/playback", auth, R"({"action":"reset"})", lan).status == 400,
                 "rejects an unknown action");

    int queuedIndex = -1;
    QPair<int, int> moved{-1, -1};
    int removedIndex = -1;
    connect(&remote, &RemoteControlServer::queueTrackRequested, [&](int index) { queuedIndex = index; });
    connect(&remote, &RemoteControlServer::queueMoveRequested, [&](int from, int to) { moved = {from, to}; });
    connect(&remote, &RemoteControlServer::queueRemoveRequested, [&](int index) { removedIndex = index; });
    remote.m_upNext = {QVariantMap{{"index", 4}, {"title", "Next"}, {"filePath", "C:/Music/next.flac"}}};
    const QJsonArray upNext = jsonOf(remote.respond("GET", "/api/queue", auth, {}, lan).body).value("tracks").toArray();
    const QJsonObject queued = upNext.isEmpty() ? QJsonObject() : upNext[0].toObject();
    check.expect(upNext.size() == 1, "serves the queue");
    check.expect(queued.value("title") == "Next", "names queued songs");
    check.expect(!queued.contains("filePath"), "keeps file paths off the phone");
    check.expect(!queued.value("artworkKey").toString().isEmpty(), "gives queued songs an artwork key");
    const QVariantMap serverTrack{{"filePath", "jellyfin:Home/Item9"}};
    remote.setCoverLookup([](const QString &) { return QString(); });
    check.expect(remote.artworkKeyFor(serverTrack).isEmpty(),
                 "gives a server song no artwork key until the computer has its cover");
    const QVariantList queueBefore = remote.m_upNext;
    remote.m_upNext = {serverTrack};
    remote.respond("GET", "/api/queue", auth, {}, lan);
    const auto queueRevision = [&] {
        return jsonOf(remote.respond("GET", "/api/playback", auth, {}, lan).body).value("queueRevision").toInt();
    };
    const int revisionBefore = queueRevision();
    // The first call fetches the covers, so the queue isn't asked for again until one is here.
    int lookups = 0;
    remote.setCoverLookup([&](const QString &) {
        ++lookups;
        return QString();
    });
    remote.coversArrived();
    check.expect(lookups > 0 && queueRevision() == revisionBefore,
                 "asks for a blank queued cover without asking the phone for the queue again");
    QTemporaryDir covers;
    const QString coverPath = covers.filePath("cover.jpg");
    QFile(coverPath).open(QIODevice::WriteOnly);
    remote.setCoverLookup([&](const QString &) { return QUrl::fromLocalFile(coverPath).toString(); });
    check.expect(!remote.artworkKeyFor(serverTrack).isEmpty() && remote.coverFile(serverTrack) == coverPath,
                 "serves a server song's cover once the computer has it");
    remote.coversArrived();
    const int revisionAfter = queueRevision();
    remote.coversArrived();
    check.expect(revisionAfter == revisionBefore + 1 && queueRevision() == revisionAfter,
                 "asks the phone for the queue again once, when a queued song's cover arrives");
    remote.m_upNext = queueBefore;
    remote.setCoverLookup({});
    check.expect(remote.respond("POST", "/api/queue/move", auth, R"({"from":5,"to":3})", lan).status == 200,
                 "accepts a queue move");
    check.expect(moved == QPair<int, int>{5, 3}, "moves a queued song");
    check.expect(remote.respond("POST", "/api/queue/remove", auth, R"({"index":6})", lan).status == 200,
                 "accepts a queue removal");
    check.expect(removedIndex == 6, "removes a queued song");
    check.expect(remote.respond("POST", "/api/queue", auth, R"({"index":4})", lan).status == 200,
                 "accepts a queued song");
    check.expect(queuedIndex == 4, "plays a queued song");

    check.expect(remote.respond("GET", "/api/artwork?code=ABC234", {}, {}, lan).status != 401,
                 "takes the code in an artwork link");
    check.expect(remote.respond("GET", "/api/queue?code=ABC234", {}, {}, lan).status == 401,
                 "takes the code in no other link");
    check.expect(remote.respond("GET", "/api/artwork?code=WRONG1", {}, {}, lan).status == 401,
                 "checks the code in an artwork link");

    remote.m_serverTracks = {
        QVariantMap{{"title", "One"}, {"artist", "Ann"}, {"filePath", "jellyfin:Home/1"}},
        QVariantMap{{"title", "Two"}, {"artist", "Bo"}, {"filePath", "jellyfin:Home/2"}},
    };
    QStringList queuedSongs;
    connect(&remote, &RemoteControlServer::queueSongsRequested, [&](const QVariantList &tracks, bool next) {
        queuedSongs = {next ? "next" : "last"};
        for (const QVariant &track : tracks)
            queuedSongs.append(track.toMap().value("title").toString());
    });
    const auto queueSongs = [&](const QByteArray &body) {
        return jsonOf(remote.respond("POST", "/api/queue/next", auth, body, lan).body).value("queued").toInt(-1);
    };
    check.expect(queueSongs(R"({"title":"One","artist":"Ann"})") == 1 && queuedSongs == QStringList{"next", "One"},
                 "plays an older phone's song next");
    check.expect(queueSongs(R"({"tracks":[{"title":"Two","artist":"Bo"},{"title":"Gone","artist":"Cy"},
                                {"title":"One","artist":"Ann"}],"last":true})") == 2 &&
                     queuedSongs == QStringList{"last", "Two", "One"},
                 "adds the songs it has to the end, in the phone's order");
    queuedSongs.clear();
    check.expect(queueSongs(R"({"tracks":[{"title":"Gone","artist":"Cy"}]})") == 0 && queuedSongs.isEmpty(),
                 "tells the phone when it has none of the songs");
    check.expect(remote.respond("POST", "/api/queue/next", auth, R"({"artist":"Ann"})", lan).status == 400,
                 "rejects play next without a title");

    for (int i = 0; i < kMaxFailedAttempts; ++i)
        remote.respond("GET", "/api/playback", "Bearer WRONG1", {}, lan);
    check.expect(remote.respond("GET", "/api/playback", auth, {}, lan).status == 429, "locks out guessing");
    check.expect(remote.respond("GET", "/api/playback", auth, {}, QHostAddress("192.168.1.21")).status == 200,
                 "locks out only the guessing device");
    for (int i = 0; i < kMaxRecentFailures; ++i)
        remote.respond("GET", "/api/playback", "Bearer WRONG1", {}, QHostAddress(0x0a000001 + i));
    check.expect(remote.respond("GET", "/api/playback", auth, {}, QHostAddress("10.1.0.1")).status == 429,
                 "stops guesses spread over many addresses");
    check.expect(remote.respond("GET", "/api/playback", auth, {}, QHostAddress("192.168.1.21")).status == 200,
                 "still answers a phone it knows");
    return check.passed();
}

bool RemoteControlServer::checkPhone() {
    PlayerController player;
    LibraryController library;
    RemoteControlServer remote(&player, &library);
    remote.setCode("ABC234");
    const QHostAddress lan("192.168.1.20");
    const QByteArray auth = "Bearer ABC234";
    const char *phone = "motorola edge 40";
    SelfCheck check("Remote control phone");

    QVariantList handedTracks;
    qint64 handedPosition = -1;
    connect(&remote, &RemoteControlServer::handoffRequested,
            [&](const QVariantList &tracks, int, qint64 positionMs, bool) {
                handedTracks = tracks;
                handedPosition = positionMs;
            });
    const Response handoff =
        remote.respond("POST", "/api/handoff", auth,
                       R"({"tracks":[{"title":"A","artist":"B"}],"index":0,"positionMs":61000,"playing":true})", lan);
    check.expect(handoff.status == 200, "accepts a handoff");
    check.expect(jsonOf(handoff.body).value("played") == QJsonValue(false), "has the phone keep an unknown song");
    check.expect(handedTracks.size() == 1, "hands over the queue");
    check.expect(handedTracks.value(0).toMap().value("title") == "A", "hands over song details");
    check.expect(handedPosition == 61000, "hands over the position");

    const auto checkIn = [&](const QByteArray &body) {
        return jsonOf(remote.respond("POST", "/api/phone-state", auth, body, lan, phone).body);
    };
    const QVariantMap ownLook{{"theme", "dark"}, {"accent", "amber"}, {"customColor", "#C23B30"}, {"changedAt", 1000}};
    remote.setProperty("look", ownLook);
    check.expect(!checkIn(R"({"look":{"theme":"light","changedAt":2000}})").contains("look") &&
                     remote.property("look").toMap() == ownLook,
                 "swaps no look while matching is off");
    remote.setProperty("lookSyncEnabled", true);
    check.expect(checkIn("{}").value("look").toObject().value("accent") == "amber", "sends this computer's look");
    checkIn(R"({"look":{"theme":"light","accent":"cyan","changedAt":500}})");
    check.expect(remote.property("look").toMap() == ownLook, "keeps its own newer look");
    checkIn(R"({"look":{"theme":"light","changedAt":2000}})");
    QVariantMap look = remote.property("look").toMap();
    check.expect(look.value("theme") == "light" && look.value("accent") == "amber" && look.value("changedAt") == 2000,
                 "takes a phone's newer theme without an accent");
    checkIn(R"({"look":{"theme":"pink","accent":"custom","customColor":"red","changedAt":3000}})");
    look = remote.property("look").toMap();
    check.expect(look.value("theme") == "light" && look.value("accent") == "amber" && look.value("changedAt") == 2000,
                 "ignores an unknown look");
    checkIn(R"({"look":{"accent":"custom","customColor":"#112233\n","changedAt":3500}})");
    check.expect(remote.property("look").toMap().value("accent") == "amber", "refuses a color with more after it");
    checkIn(R"({"look":{"accent":"custom","customColor":"#112233","changedAt":4000}})");
    look = remote.property("look").toMap();
    check.expect(look.value("accent") == "custom" && look.value("customColor") == "#112233",
                 "takes a phone's own color");
    remote.setProperty("lookSyncEnabled", false);

    checkIn(R"({"title":"Song"})");
    check.expect(remote.controllerName().isEmpty(), "doesn't count a check-in as control");
    remote.respond("GET", "/api/playback", auth, {}, lan, phone);
    check.expect(remote.controllerName() == phone, "names the phone in control");
    remote.continueOnPhone();
    const auto handoffAsked = [&] {
        return jsonOf(remote.respond("GET", "/api/playback", auth, {}, lan, phone).body)
            .value("handoffRequested")
            .toBool();
    };
    check.expect(handoffAsked(), "asks the phone to take over");
    check.expect(!handoffAsked(), "asks the phone to take over once");

    checkIn(R"({"title":"Song","artist":"Ann","isPlaying":true})");
    remote.sendToPhone("pause");
    check.expect(checkIn(R"({"title":"Song","isPlaying":true})").value("commands") == QJsonArray{"pause"},
                 "relays a command to the phone");
    check.expect(remote.phonePlayback().value("name") == phone, "shows the phone's playback");
    check.expect(checkIn(R"({"title":"Song"})").value("commands").toArray().isEmpty(), "relays a command once");

    const QByteArray playing =
        R"({"title":"Song","artist":"Ann","isPlaying":true,"positionMs":1000,"durationMs":200000,"volumePercent":50})";
    checkIn(playing);
    remote.sendToPhone("pause");
    check.expect(!remote.phonePlayback().value("isPlaying").toBool(), "shows a pause before the phone hears it");
    remote.sendToPhone("play");
    remote.sendToPhone("seek:9000");
    const auto shown = [&](const char *key) { return remote.phonePlayback().value(key).toInt(); };
    check.expect(shown("positionMs") == 9000, "shows a seek before the phone hears it");
    remote.sendToPhone("volume:20");
    remote.sendToPhone("volume:30");
    remote.sendToPhone("next");
    remote.sendToPhone("next");
    // Playing, the place moves between commands.
    const int position = shown("positionMs");
    check.expect(remote.phonePlayback().value("isPlaying").toBool() && position >= 9000 && shown("volumePercent") == 30,
                 "shows commands before the phone hears them");
    check.expect(checkIn(playing).value("commands") == QJsonArray{"play", "seek:9000", "volume:30", "next", "next"},
                 "sends only the last play or pause and slider value, and every skip");
    check.expect(shown("positionMs") == position && shown("volumePercent") == 30,
                 "keeps what commands do through the check-in that collects them");
    remote.sendToPhone("volume:40");
    check.expect(!checkIn(R"({"title":"Song","artist":"Ann","isPlaying":false,"positionMs":3000,"volumePercent":50})")
                         .value("commands")
                         .toArray()
                         .isEmpty() &&
                     !remote.phonePlayback().value("isPlaying").toBool() && shown("positionMs") == 3000 &&
                     shown("volumePercent") == 40,
                 "keeps only what a waiting command changes through a check-in");
    checkIn(playing);
    remote.sendToPhone("volume:35");
    checkIn(R"({"title":"Other","artist":"Ann","isPlaying":true,"volumePercent":50})");
    check.expect(shown("volumePercent") == 35, "keeps a waiting volume when the phone moves to the next song");
    checkIn(R"({"title":"Song","artist":"Ann","isPlaying":false,"positionMs":1000,"durationMs":200000})");
    remote.sendToPhone("seek:9000");
    const qint64 beforeResume = QDateTime::currentMSecsSinceEpoch();
    checkIn(R"({"title":"Song","artist":"Ann","isPlaying":true,"positionMs":1000,"durationMs":200000})");
    const qint64 resumedAt = remote.phonePlayback().value("updatedAt").toLongLong();
    check.expect(shown("positionMs") == 9000 && resumedAt >= beforeResume,
                 "counts a seek made while paused from when the phone plays again");
    checkIn(playing);
    for (int i = 0; i < 8; ++i)
        remote.sendToPhone("next");
    remote.sendToPhone("pause");
    check.expect(remote.phonePlayback().value("isPlaying").toBool(), "doesn't show a command that didn't fit");
    checkIn(playing);
    checkIn(playing);
    check.expect(shown("positionMs") == 1000 && shown("volumePercent") == 50, "follows the phone again afterwards");
    check.expect(checkIn(R"({"title":"Cover","artist":"Ann"})").value("needsArtwork").toBool(),
                 "asks for the phone's cover");
    check.expect(!checkIn(R"({"title":"Cover","artist":"Ann","artwork":"/9j/AA=="})").value("needsArtwork").toBool(),
                 "takes the phone's cover");
    check.expect(!checkIn(R"({"title":"Cover","artist":"Ann","positionMs":5000})").value("needsArtwork").toBool(),
                 "keeps the cover through a position update");
    check.expect(remote.phonePlayback().value("artwork") == "data:image/jpeg;base64,/9j/AA==",
                 "shows the phone's cover");
    check.expect(remote.phonePlayback().value("positionMs").toInt() == 5000, "shows the phone's position");
    check.expect(checkIn(R"({"title":"Next","artist":"Ann"})").value("needsArtwork").toBool(),
                 "asks for a new song's cover");

    remote.disconnectPhone(phone);
    const auto pollAsks = [&](const QByteArray &device) {
        return jsonOf(remote.respond("GET", "/api/playback", auth, {}, lan, device).body)
            .value("disconnectRequested")
            .toBool();
    };
    check.expect(remote.phonePlayback().isEmpty(), "forgets a disconnected phone");
    check.expect(!pollAsks("pixel 9"), "leaves other phones connected");
    check.expect(checkIn(R"({"title":"Next","isPlaying":true})").value("commands") == QJsonArray{"disconnect"},
                 "tells the phone to disconnect");
    check.expect(remote.phonePlayback().isEmpty(), "ignores a disconnected phone's check-in");
    check.expect(!pollAsks(phone), "tells the phone to disconnect once");
    check.expect(checkIn(R"({"title":"Cover","artist":"Ann"})").value("commands").toArray().isEmpty(),
                 "sends nothing more after a disconnect");
    check.expect(!remote.phonePlayback().isEmpty(), "shows the phone again once it checks in");

    remote.playNextOnPhone("Two", "Bo");
    const auto playNext = [&] { return checkIn(R"({"title":"Song","isPlaying":true})").value("playNext").toArray(); };
    check.expect(playNext() == QJsonArray{QJsonObject{{"title", "Two"}, {"artist", "Bo"}}},
                 "relays play next to the phone");
    check.expect(playNext().isEmpty(), "relays play next once");

    const char *other = "pixel 9";
    const auto asOther = [&](const char *method, const char *path, const QByteArray &body) {
        return jsonOf(remote.respond(method, path, auth, body, lan, other).body);
    };
    const QByteArray paused = R"({"title":"Song","isPlaying":false})";
    const QByteArray otherPlaying = R"({"title":"Else","isPlaying":true})";
    const auto shownName = [&] { return remote.phonePlayback().value("name"); };
    int changes = 0;
    connect(&remote, &RemoteControlServer::controllerChanged, &remote, [&] { ++changes; });
    remote.respond("POST", "/api/volume", auth, R"({"percent":50})", lan, phone);
    remote.continueOnPhone();
    changes = 0;
    check.expect(!asOther("GET", "/api/playback", {}).value("handoffRequested").toBool() && changes == 0 &&
                     remote.controllerName() == phone && handoffAsked(),
                 "keeps the phone in control while another is connected");
    asOther("POST", "/api/volume", R"({"percent":50})");
    remote.respond("GET", "/api/playback", auth, {}, lan, phone);
    check.expect(remote.controllerName() == other && changes == 1, "follows another phone once it's used");

    remote.sendToPhone("next");
    remote.playNextOnPhone("Two", "Bo");
    const QJsonObject otherReply = asOther("POST", "/api/phone-state", otherPlaying);
    check.expect(shownName() == phone && otherReply.value("commands").toArray().isEmpty() &&
                     otherReply.value("playNext").toArray().isEmpty(),
                 "keeps what's pressed for the playing phone from another");
    const QJsonObject ownReply = checkIn(paused);
    check.expect(ownReply.value("commands") == QJsonArray{"next"} && ownReply.value("playNext").toArray().size() == 1,
                 "still sends it to the playing phone");
    remote.sendToPhone("next");
    check.expect(asOther("POST", "/api/phone-state", otherPlaying).value("commands").toArray().isEmpty() &&
                     shownName() == other,
                 "shows another phone that plays while this one is paused");
    checkIn(paused);
    remote.disconnectPhone(phone);
    check.expect(shownName() == other && checkIn(paused).value("commands") == QJsonArray{"disconnect"} &&
                     shownName() == other,
                 "disconnects one phone and keeps the other");
    return check.passed();
}

bool RemoteControlServer::checkPairing() {
    PlayerController player;
    LibraryController library;
    RemoteControlServer remote(&player, &library);
    QTemporaryDir backups;
    remote.m_backupsDir = backups.path();
    const QHostAddress lan("192.168.1.20");
    SelfCheck check("Remote control pairing");
    // Default when never saved.
    check.expect(!remote.usedBefore(), "starts off on a new install");
    remote.setPairedPhones({QVariantMap{{"name", "Pixel"}, {"code", "XYZ789"}}});
    check.expect(remote.usedBefore(), "stays on with a paired phone");
    remote.setPairedPhones(
        {QVariantMap{{"name", "Pixel"}, {"code", "XYZ789"}}, QVariantMap{{"name", "Pixel 2"}, {"code", "XYZ790"}}});
    remote.respond("POST", "/api/volume", "Bearer XYZ790", R"({"percent":50})", lan, "Pixel");
    check.expect(remote.controllerName() == "Pixel 2", "tells apart paired phones that send the same name");
    remote.setPairedPhones({});
    remote.setCode("ABC234");
    check.expect(remote.usedBefore(), "stays on when a phone may have typed the code");
    const auto askWithoutNumber = [&] {
        return remote.respond("POST", "/api/pair-request", {}, R"({"name":"Pixel"})", lan);
    };
    int refusals = 0;
    connect(&remote, &RemoteControlServer::unnumberedRefused, &remote, [&] { ++refusals; });
    check.expect(askWithoutNumber().status == 426 && askWithoutNumber().status == 426 &&
                     remote.pairingRequest().isEmpty() && refusals == 1,
                 "refuses a phone without a number unless it's allowed, and says so once");
    check.expect(remote.respond("GET", "/api/playback", "Bearer ABC234", {}, lan).status == 200,
                 "pairs a refused phone by its code");
    remote.m_allowsUnnumbered = true;
    const auto pairingId = [&] { return jsonOf(askWithoutNumber().body).value("id").toString(); };
    const auto pairingStatus = [&](const QString &id) {
        return jsonOf(remote.respond("GET", "/api/pair-request?id=" + id.toLatin1(), {}, {}, lan).body);
    };
    const auto playbackStatus = [&](const QByteArray &authorization) {
        return remote.respond("GET", "/api/playback", authorization, {}, lan).status;
    };

    remote.m_codesUnread = true;
    check.expect(askWithoutNumber().status == 503, "pairs no phone while the codes can't be saved");
    remote.m_codesUnread = false;
    const QString allowedId = pairingId();
    check.expect(!allowedId.isEmpty(), "gives a pairing request an id");
    check.expect(remote.pairingRequest() == "Pixel", "shows who asks to pair");
    check.expect(remote.respond("POST", "/api/pair-request", {}, R"({"name":"Other"})", lan).status == 409,
                 "takes one pairing request at a time");
    check.expect(pairingStatus(allowedId).value("status") == "waiting", "keeps the phone waiting");
    check.expect(remote.respond("GET", "/api/pair-request?id=guess", {}, {}, lan).status == 404,
                 "rejects an unknown pairing id");
    remote.answerPairing(true);
    check.expect(remote.respond("POST", "/api/pair-request", {}, R"({"name":"Other"})", lan).status == 409,
                 "keeps an allowed request until the phone collects it");
    const QByteArray phoneCode = pairingStatus(allowedId).value("code").toString().toLatin1();
    check.expect(phoneCode.size() == 6, "gives the phone a code");
    check.expect(phoneCode != "ABC234", "gives the phone a code of its own");
    check.expect(remote.pairedPhones().value(0).toMap().value("name") == "Pixel", "lists the paired phone");
    check.expect(playbackStatus("Bearer " + phoneCode) == 200, "accepts the phone's code");
    check.expect(remote.respond("GET", "/api/pair-request?id=" + allowedId.toLatin1(), {}, {}, lan).status == 404,
                 "hands the code over once");

    const QString secondId = pairingId();
    remote.answerPairing(true);
    const QByteArray secondCode = pairingStatus(secondId).value("code").toString().toLatin1();
    check.expect(remote.pairedPhones().value(1).toMap().value("name") == "Pixel 2" &&
                     playbackStatus("Bearer " + phoneCode) == 200 && playbackStatus("Bearer " + secondCode) == 200,
                 "keeps a phone of the same name paired");
    remote.unpairPhone(QString::fromLatin1(secondCode));

    remote.unpairPhone(QString::fromLatin1(phoneCode));
    check.expect(remote.pairedPhones().isEmpty(), "unpairs the phone");
    check.expect(playbackStatus("Bearer " + phoneCode) == 401, "refuses an unpaired phone's code");
    check.expect(playbackStatus("Bearer ABC234") == 200, "keeps the computer's own code");

    const QString deniedId = pairingId();
    remote.answerPairing(false);
    const QJsonObject denied = pairingStatus(deniedId);
    check.expect(denied.value("status") == "denied", "tells a denied phone");
    check.expect(!denied.contains("code"), "gives a denied phone no code");
    check.expect(!remote.m_declinedAddresses.isEmpty() && pairingId().isEmpty(),
                 "makes a phone that was turned down wait before asking again");
    remote.m_declinedAddresses.clear();
    check.expect(
        remote.respond("POST", "/api/pair-request", {}, R"({"name":"Pixel"})", QHostAddress("8.8.8.8")).status == 403,
        "refuses pairing from outside the network");

    // Same values as the Android test.
    const QByteArray fingerprint = QCryptographicHash::hash("example certificate", QCryptographicHash::Sha256);
    const QByteArray phoneBytes = QByteArray::fromHex("000102030405060708090a0b0c0d0e0f");
    const QByteArray commit = QCryptographicHash::hash(phoneBytes, QCryptographicHash::Sha256).toHex();
    check.expect(codeCheck("ABC234", fingerprint) == "B2JT", "works out the end of the code");
    check.expect(commit == "be45cb2605bf36bebde684841a28f0fd43c69850a3dce5fedba69928ee3a8991", "hashes as phones do");
    check.expect(matchingNumber(fingerprint, phoneBytes, QByteArray::fromHex("101112131415161718191a1b1c1d1e1f")) ==
                     "179 574",
                 "works out the number to compare");

    check.expect(remote.codeWithCheck() == "ABC234", "shows the code alone without a certificate");
    remote.m_fingerprint = fingerprint;
    check.expect(remote.codeWithCheck() == "ABC234-B2JT", "shows the code with its end");
    const auto mediaStatus = [&](const QByteArray &code) {
        return remote.respond("GET", "/api/artwork?id=missing&code=" + code, {}, {}, lan).status;
    };
    check.expect(playbackStatus("Bearer ABC234") == 200 && playbackStatus("Bearer ABC234-B2JT") == 200 &&
                     mediaStatus("ABC234") == 404 && mediaStatus("ABC234-B2JT") == 404,
                 "accepts the code with and without its end");
    check.expect(playbackStatus("Bearer ABC234-AAAA") == 401 && playbackStatus("Bearer ABC234-") == 401 &&
                     playbackStatus("Bearer B2JT") == 401 && mediaStatus("ABC234-AAAA") == 401,
                 "refuses a code with a wrong end");

    const auto post = [&](const QJsonObject &request) {
        return remote.respond("POST", "/api/pair-request", {}, QJsonDocument(request).toJson(), lan);
    };
    const auto ask = [&] { return jsonOf(post({{"name", "Pixel"}, {"commit", QString::fromLatin1(commit)}}).body); };
    const QString reveal = QString::fromLatin1(phoneBytes.toHex());
    const QJsonObject asked = ask();
    const QString id = asked.value("id").toString();
    const QByteArray nonce = QByteArray::fromHex(asked.value("nonce").toString().toLatin1());
    check.expect(nonce.size() == 16, "answers with its own random bytes");
    check.expect(remote.pairingRequest().isEmpty() && pairingStatus(id).value("status") == "waiting",
                 "doesn't ask before the phone's bytes arrive");
    check.expect(remote.m_pairingTimeout.interval() == 15 * 1000, "waits only briefly for the phone's bytes");
    remote.answerPairing(true);
    remote.answerPairing(false);
    check.expect(pairingStatus(id).value("status") == "waiting", "can't be answered before there is a prompt");
    check.expect(post({{"id", "guess"}, {"reveal", reveal}}).status == 404, "refuses bytes for an unknown request");
    check.expect(post({{"id", id}, {"reveal", reveal}}).status == 200 && remote.pairingRequest() == "Pixel" &&
                     remote.pairingNumber() == matchingNumber(fingerprint, phoneBytes, nonce),
                 "asks with the number to compare");
    check.expect(remote.m_pairingTimeout.interval() == 60 * 1000, "gives a minute to answer");
    const QString shown = remote.pairingNumber();
    check.expect(post({{"id", id}, {"reveal", QString(32, '0')}}).status == 400 && remote.pairingNumber() == shown &&
                     remote.pairingRequest() == "Pixel",
                 "keeps the prompt when bytes are sent twice");
    remote.answerPairing(true);
    check.expect(!remote.m_numberSeen, "still takes older phones until one with a number is paired");
    check.expect(pairingStatus(id).value("code").toString().size() == 6, "pairs a phone that showed a number");
    check.expect(remote.m_numberSeen && askWithoutNumber().status == 426,
                 "refuses a phone without a number once one had it");
    const QByteArray olderPhone = remote.pairedPhones().constFirst().toMap().value("code").toString().toLatin1();
    remote.m_allowsUnnumbered = false;
    check.expect(playbackStatus("Bearer " + olderPhone) == 200, "keeps phones paired when new ones need a number");
    remote.m_allowsUnnumbered = true;
    remote.m_numberSeen = false;

    const QJsonObject again = ask();
    check.expect(again.value("nonce") != asked.value("nonce"), "picks new random bytes each time");
    check.expect(post({{"id", again.value("id")}, {"reveal", QString(32, '0')}}).status == 400 &&
                     remote.pairingRequest().isEmpty() && remote.m_pairingRequestId.isEmpty(),
                 "drops a request whose bytes don't match");
    for (const QJsonValue &bad : {QJsonValue("be45"), QJsonValue(QString(64, 'g')), QJsonValue(), QJsonValue(5)})
        check.expect(post({{"name", "Pixel"}, {"commit", bad}}).status == 400, "refuses a damaged hash");

    const QString oldId = pairingId();
    check.expect(remote.pairingRequest() == "Pixel" && remote.pairingNumber().isEmpty(),
                 "asks at once, with no number, for an older phone");
    check.expect(remote.m_pairingTimeout.interval() == 60 * 1000, "gives a minute to answer an older phone");
    check.expect(post({{"id", oldId}, {"reveal", reveal}}).status == 400 && remote.pairingNumber().isEmpty(),
                 "gives an older phone's request no number later");
    remote.answerPairing(true);
    check.expect(pairingStatus(oldId).value("status") == "allowed", "still pairs an older phone");
    check.expect(!remote.m_numberSeen, "doesn't count an older phone as one with a number");

    QString replaced;
    connect(&remote, &RemoteControlServer::pairingReplaced, &remote, [&](const QString &name) { replaced = name; });
    // As the app does when its prompt goes away.
    connect(&remote, &RemoteControlServer::pairingRequestChanged, &remote, [&] {
        if (remote.pairingRequest().isEmpty())
            remote.answerPairing(false);
    });
    const QString blockingId = pairingId();
    check.expect(remote.m_pairingAddress == "192.168.1.20", "knows which address asks");
    const QString numberedId = ask().value("id").toString();
    check.expect(!numberedId.isEmpty() && replaced == "Pixel" && pairingStatus(blockingId).isEmpty(),
                 "puts a phone with a number before one without");
    check.expect(post({{"id", numberedId}, {"reveal", reveal}}).status == 200 && !remote.pairingNumber().isEmpty(),
                 "asks for the phone that took over");
    check.expect(post({{"name", "Other"}, {"commit", QString::fromLatin1(commit)}}).status == 409 &&
                     askWithoutNumber().status == 409,
                 "lets nobody take over from a phone with a number");
    remote.answerPairing(true);
    check.expect(pairingStatus(numberedId).value("status") == "allowed", "pairs the phone that took over");

    // One attempt was already abandoned above.
    const auto giveUp = [&] { post({{"id", ask().value("id")}, {"reveal", QString(32, '0')}}); };
    giveUp();
    check.expect(!remote.pairingPaused(), "allows a few failed attempts");
    ask();
    QMetaObject::invokeMethod(&remote.m_pairingTimeout, "timeout");
    check.expect(remote.pairingPaused() && remote.m_pairingRequestId.isEmpty(),
                 "pauses pairing after several attempts are given up");
    check.expect(post({{"name", "Pixel"}, {"commit", QString::fromLatin1(commit)}}).status == 429 &&
                     askWithoutNumber().status == 429,
                 "answers no phone while paused");
    check.expect(playbackStatus("Bearer ABC234") == 200, "keeps paired phones working while paused");
    remote.setPartyMode(true);
    const QJsonObject guest = jsonOf(post({{"name", "Sam"}, {"guest", true}}).body);
    check.expect(!guest.value("id").toString().isEmpty(), "still lets guests ask while paused");
    remote.answerPairing(false);
    pairingStatus(guest.value("id").toString());
    remote.m_declinedAddresses.clear();
    remote.resumePairing();
    const QString finalId = ask().value("id").toString();
    post({{"id", finalId}, {"reveal", reveal}});
    remote.answerPairing(true);
    check.expect(!remote.pairingPaused() && pairingStatus(finalId).value("status") == "allowed",
                 "pairs again once resumed");
    giveUp();
    check.expect(!remote.pairingPaused(), "starts counting again once resumed");
    return check.passed();
}

bool RemoteControlServer::checkParty() {
    PlayerController player;
    LibraryController library;
    RemoteControlServer remote(&player, &library);
    remote.setCode("ABC234");
    const QHostAddress lan("192.168.1.20");
    SelfCheck check("Remote control party mode");
    const auto join = [&] {
        const QString id =
            jsonOf(remote.respond("POST", "/api/pair-request", {}, R"({"name":"Sam","guest":true})", lan).body)
                .value("id")
                .toString();
        remote.answerPairing(true);
        return jsonOf(remote.respond("GET", "/api/pair-request?id=" + id.toLatin1(), {}, {}, lan).body)
            .value("code")
            .toString()
            .toLatin1();
    };

    check.expect(remote.respond("POST", "/api/pair-request", {}, R"({"name":"Sam","guest":true})", lan).status == 403,
                 "turns guests away while party mode is off");
    remote.setPartyMode(true);
    const QByteArray guest = "Bearer " + join();
    check.expect(remote.partyGuests().size() == 1 && remote.pairedPhones().isEmpty(),
                 "lists a guest apart from phones");
    check.expect(remote.respond("GET", "/api/library?q=a", guest, {}, lan).status == 200, "lets a guest search");
    check.expect(remote.respond("GET", "/api/party", guest, {}, lan).status == 200, "shows a guest the party");
    for (int i = 0; i < kMaxRecentFailures; ++i)
        remote.respond("GET", "/api/playback", "Bearer WRONG1", {}, QHostAddress(0x0a000001 + i));
    check.expect(remote.respond("GET", "/api/party", guest, {}, lan).status == 200,
                 "keeps a guest in while others guess codes");
    const QHostAddress newcomer("192.168.1.30");
    check.expect(
        remote.respond("GET", "/api/playback", "Bearer ABC234", {}, newcomer).status == 429 &&
            remote.respond("POST", "/api/pair-request", {}, R"({"name":"Ann","guest":true})", newcomer).status == 200,
        "lets someone new ask while others guess codes, but not try a code");
    check.expect(remote.respond("POST", "/api/playback", guest, R"({"action":"next"})", lan).status == 403,
                 "keeps a guest away from playback");
    check.expect(remote.respond("GET", "/api/likes", guest, {}, lan).status == 403, "keeps a guest away from likes");
    check.expect(remote.respond("POST", "/api/party/add", guest, R"({"id":"missing"})", lan).status == 400,
                 "refuses a song not in the library");
    check.expect(remote.respond("POST", "/api/party/add", "Bearer ABC234", R"({"id":"x"})", lan).status != 200,
                 "adds songs for guests only");
    remote.setPartyMode(false);
    check.expect(remote.respond("GET", "/api/party", guest, {}, lan).status == 401, "ends guest codes with the party");

    const auto song = [](int index, const QString &path) { return QVariantMap{{"index", index}, {"filePath", path}}; };
    const QVariantList upNext{song(4, "a1"), song(5, "b1"), song(6, "a2"), song(7, "x"), song(8, "y")};
    const QHash<QString, QString> waiting{{"a1", "Ann"}, {"b1", "Bo"}, {"a2", "Ann"}};
    check.expect(partyInsertIndex({}, {}, "Ann") == -1, "puts the first guest song next");
    check.expect(partyInsertIndex(upNext, waiting, "Bo") == 7,
                 "gives a guest's second song its turn after others' second");
    check.expect(partyInsertIndex(upNext, waiting, "Cy") == 6, "lets a new guest in after everyone's first song");
    check.expect(partyInsertIndex(upNext, waiting, "Ann") == 7, "puts a guest's third song after the second round");
    return check.passed();
}

bool RemoteControlServer::checkLibraryData() {
    PlayerController player;
    LibraryController library;
    RemoteControlServer remote(&player, &library);
    remote.setCode("ABC234");
    const QHostAddress lan("192.168.1.20");
    const QByteArray auth = "Bearer ABC234";
    SelfCheck check("Remote control library data");

    check.expect(LibraryController::matchKey({{"title", " One "}, {"artist", "ANN"}}) ==
                     QString("one") + QChar(0x1f) + "ann",
                 "keys songs by title and artist");
    check.expect(LibraryController::matchKey({{"title", "  "}, {"fileName", "Two.mp3"}}) ==
                     QString("two.mp3") + QChar(0x1f),
                 "keys untitled songs by file name");

    const auto likesRevision = [&] {
        return jsonOf(remote.respond("GET", "/api/likes", auth, {}, lan).body).value("revision").toInt();
    };
    const int revisionBefore = likesRevision();
    remote.setProperty("favoritePaths", QStringList{"C:/Music/One.mp3"});
    QStringList unlikedPaths{"unchanged"};
    connect(&remote, &RemoteControlServer::likesChangeRequested,
            [&](const QStringList &, const QStringList &unlike) { unlikedPaths = unlike; });
    check.expect(likesRevision() == revisionBefore + 1, "counts a change to likes");
    check.expect(remote.respond("POST", "/api/likes", auth, R"({"like":[],"unlike":["a"]})", lan).status == 200,
                 "accepts the phone's likes");
    check.expect(unlikedPaths.isEmpty(), "ignores unlikes for songs outside the library");
    check.expect(remote.respond("POST", "/api/likes", auth, R"({"like":"a"})", lan).status == 400,
                 "rejects malformed likes");
    // Two launches stand in for a restart.
    const RemoteControlServer relaunched(&player, &library);
    check.expect(jsonOf(remote.respond("GET", "/api/likes", auth, {}, lan).body).value("revision").toInt() !=
                     relaunched.m_likesRevision,
                 "starts the likes revision somewhere new each launch, so a phone doesn't take it as already synced");

    const QString serverSong = "jellyfin:Home/Item1";
    const QString serverKey = LibraryController::matchKey({{"title", "Far"}, {"artist", "Bo"}});
    const QString otherKey = LibraryController::matchKey({{"title", "Near"}, {"artist", "Bo"}});
    remote.setProperty(
        "serverTracks",
        QVariantList{QVariantMap{{"title", "Far"}, {"artist", "Bo"}, {"filePath", serverSong}},
                     QVariantMap{{"title", "Near"}, {"artist", "Bo"}, {"filePath", "jellyfin:Home/Item2"}}});
    remote.setProperty("favoritePaths", QStringList{"C:/Music/One.mp3", serverSong.toLower()});
    const QJsonObject serverLikes = jsonOf(remote.respond("GET", "/api/likes", auth, {}, lan).body);
    check.expect(serverLikes.value("liked").toArray().contains(serverKey), "sends liked server songs to the phone");
    check.expect(serverLikes.value("library").toArray().contains(otherKey) &&
                     !serverLikes.value("liked").toArray().contains(otherKey),
                 "lists unliked server songs as not liked");
    QStringList likedPaths;
    connect(&remote, &RemoteControlServer::likesChangeRequested,
            [&](const QStringList &like, const QStringList &) { likedPaths = like; });
    const QJsonObject phoneLike{{"like", QJsonArray{otherKey}}, {"unlike", QJsonArray{}}};
    remote.respond("POST", "/api/likes", auth, QJsonDocument(phoneLike).toJson(QJsonDocument::Compact), lan);
    check.expect(likedPaths == QStringList{"jellyfin:Home/Item2"}, "takes the phone's likes for server songs");
    // Offline Blackout, or a server out of reach, hides the liked server song.
    const QVariantList onlyNear{QVariantMap{{"title", "Near"}, {"artist", "Bo"}, {"filePath", "jellyfin:Home/Item2"}}};
    remote.setProperty("serverTracks", onlyNear);
    const auto likesNow = [&] { return jsonOf(remote.respond("GET", "/api/likes", auth, {}, lan).body); };
    const auto lists = [](const QJsonObject &likes, const char *list, const QString &key) {
        return likes.value(QLatin1String(list)).toArray().contains(key);
    };
    const QJsonObject hidden = likesNow();
    check.expect(lists(hidden, "library", serverKey) && lists(hidden, "liked", serverKey),
                 "keeps a hidden liked server song liked");
    check.expect(lists(hidden, "library", otherKey) && !lists(hidden, "liked", otherKey),
                 "still sends other unliked songs while a liked server song is hidden");
    likedPaths.clear();
    remote.respond("POST", "/api/likes", auth, QJsonDocument(phoneLike).toJson(QJsonDocument::Compact), lan);
    check.expect(likedPaths == QStringList{"jellyfin:Home/Item2"},
                 "still takes the phone's new likes while a liked server song is hidden");
    const QJsonObject phoneUnlike{{"like", QJsonArray{}}, {"unlike", QJsonArray{serverKey}}};
    remote.respond("POST", "/api/likes", auth, QJsonDocument(phoneUnlike).toJson(QJsonDocument::Compact), lan);
    check.expect(unlikedPaths.contains(serverSong.toLower()), "takes the phone's unlike for a hidden server song");
    check.expect(remote.hiddenLikedCopies({QVariantMap{{"title", "far"}, {"artist", "BO"}}}) ==
                     QStringList{serverSong.toLower()},
                 "finds a hidden liked server copy to unlike with the song");
    check.expect(remote.hiddenLikedCopies({QVariantMap{{"title", "far"}, {"artist", "Unknown Artist"}}}).isEmpty(),
                 "doesn't take the placeholder artist as a match for a hidden liked copy");
    const QVariantMap hiddenSong = remote.likedServerSong(serverSong.toLower());
    check.expect(hiddenSong.value("title") == "Far" && hiddenSong.value("artist") == "Bo",
                 "keeps a hidden server song's title and artist as the server spells them, to unlove it");

    // A restart with the server out of reach: the saved keys load before favourites.
    const QVariantMap savedKeys = remote.property("likedServerKeys").toMap();
    remote.setProperty("favoritePaths", QStringList{});
    remote.setProperty("serverTracks", QVariantList{});
    remote.setProperty("likedServerKeys", savedKeys);
    remote.setProperty("favoritePaths", QStringList{"C:/Music/One.mp3", serverSong.toLower()});
    check.expect(lists(likesNow(), "liked", serverKey), "keeps a hidden server song liked after a restart");
    remote.setProperty("favoritePaths", QStringList{"C:/Music/One.mp3"});
    check.expect(remote.property("likedServerKeys").toMap().isEmpty(), "forgets a server song once it's unliked");
    // Untagged namesakes share a key, so they stay out of the phone's likes both ways.
    remote.setProperty(
        "serverTracks",
        QVariantList{QVariantMap{{"title", "Intro"}, {"artist", "Unknown Artist"}, {"filePath", "jellyfin:Home/A"}},
                     QVariantMap{{"title", "Intro"}, {"artist", "Unknown Artist"}, {"filePath", "jellyfin:Home/B"}}});
    remote.setProperty("favoritePaths", QStringList{"C:/Music/One.mp3", "jellyfin:home/a"});
    const QString untaggedKey = LibraryController::matchKey({{"title", "Intro"}, {"artist", "Unknown artist"}});
    check.expect(!lists(likesNow(), "library", untaggedKey) && !lists(likesNow(), "liked", untaggedKey),
                 "leaves untagged songs out of the phone's likes");
    unlikedPaths = {"unchanged"};
    const QJsonObject untaggedUnlike{{"like", QJsonArray{}}, {"unlike", QJsonArray{untaggedKey}}};
    remote.respond("POST", "/api/likes", auth, QJsonDocument(untaggedUnlike).toJson(QJsonDocument::Compact), lan);
    check.expect(unlikedPaths.isEmpty(), "doesn't unlike untagged namesakes from the phone");
    remote.setProperty("favoritePaths", QStringList{"C:/Music/One.mp3"});
    remote.setProperty("serverTracks", QVariantList{});

    check.expect(remote.respond("POST", "/api/listens", auth, R"({"listens":"x"})", lan).status == 400,
                 "rejects malformed listens");
    check.expect(jsonOf(remote.respond("GET", "/api/listens?since=0", auth, {}, lan).body).value("listens").isArray(),
                 "serves listens");

    QString receivedPlaylist;
    connect(&remote, &RemoteControlServer::playlistReceived, [&](const QString &name) { receivedPlaylist = name; });
    remote.setProperty("playlists",
                       QVariantList{QVariantMap{{"name", "Road"}, {"trackPaths", QVariantList{"C:/Music/Gone.mp3"}}}});
    const QJsonArray servedPlaylists =
        jsonOf(remote.respond("GET", "/api/playlists", auth, {}, lan).body).value("playlists").toArray();
    const QJsonObject served = servedPlaylists.isEmpty() ? QJsonObject() : servedPlaylists[0].toObject();
    check.expect(servedPlaylists.size() == 1, "serves playlists");
    check.expect(served.value("name") == "Road", "names served playlists");
    check.expect(served.value("tracks").toArray().isEmpty(), "leaves out songs that are no longer there");
    const QJsonObject sentPlaylist =
        jsonOf(remote
                   .respond("POST", "/api/playlists", auth,
                            R"({"name":" Gym ","tracks":[{"title":"One","artist":"Ann"}]})", lan)
                   .body);
    check.expect(receivedPlaylist == "Gym", "saves the phone's playlist");
    check.expect(sentPlaylist.value("matched").toInt() == 0, "counts the songs it matched");
    check.expect(sentPlaylist.value("total").toInt() == 1, "counts the songs it was sent");
    check.expect(remote.respond("POST", "/api/playlists", auth, R"({"name":"","tracks":[]})", lan).status == 400,
                 "rejects a playlist without a name");

    const QJsonObject libraryPage = jsonOf(remote.respond("GET", "/api/library?q=x&limit=5", auth, {}, lan).body);
    check.expect(libraryPage.contains("total"), "serves the library");
    check.expect(libraryPage.value("tracks").toArray().size() <= 5, "pages the library");
    check.expect(remote.respond("GET", "/api/stream?id=0123456789abcdef&code=ABC234", {}, {}, lan).status == 404,
                 "streams only library files");
    check.expect(remote.respond("GET", "/api/stream?id=0123456789abcdef&code=WRONG1", {}, {}, lan).status == 401,
                 "checks the code for a stream");
    check.expect(remote.respond("POST", "/api/library/play", auth, R"({"ids":["0123456789abcdef"]})", lan).status ==
                     400,
                 "plays only library files");

    check.expect(remote.respond("POST", "/api/backup", auth, "not a backup", lan).status == 400,
                 "rejects an invalid backup");
    QTemporaryDir backupDir;
    const QString backupPath = backupDir.filePath("backup.json");
    const auto contents = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    check.expect(saveBackup(backupPath, R"({"n":1})"), "saves a backup");
    check.expect(saveBackup(backupPath, R"({"n":2})"), "replaces a backup");
    check.expect(contents(backupPath) == R"({"n":2})", "keeps the new backup");
    check.expect(contents(backupPath + ".previous") == R"({"n":1})", "keeps the previous backup");

    check.expect(remote.respond("POST", "/api/backup", auth, R"({"n":1})", lan, {}, "../escape").status == 400,
                 "rejects a bad install ID");
    const QString dir = backupDir.filePath("phones");
    const QString shared = backupDir.filePath("shared.json");
    const QString pixelId = "00000000-0000-4000-8000-000000000001";
    const QString motoId = "00000000-0000-4000-8000-000000000002";
    const QString newId = "00000000-0000-4000-8000-000000000003";
    check.expect(backupToRestore(dir, newId, "Pixel", shared).isEmpty(), "restores nothing when there's no backup");
    check.expect(saveBackupFor(dir, {}, "Pixel", R"({"n":"shared"})", shared) &&
                     contents(shared) == R"({"n":"shared"})",
                 "keeps the shared backup for phones without an ID");
    check.expect(saveBackupFor(dir, pixelId, "Pixel", R"({"n":"pixel"})", shared) &&
                     saveBackupFor(dir, motoId, "Moto", R"({"n":"moto"})", shared),
                 "saves a backup per phone");
    check.expect(contents(backupToRestore(dir, pixelId, "Pixel", shared)) == R"({"n":"pixel"})" &&
                     contents(backupToRestore(dir, motoId, "Pixel", shared)) == R"({"n":"moto"})",
                 "restores each phone's own backup");
    check.expect(contents(backupToRestore(dir, newId, "Pixel", shared)) == R"({"n":"pixel"})",
                 "gives a reinstalled phone its own name's backup");
    check.expect(contents(backupToRestore(dir, newId, "Other", shared)) == R"({"n":"shared"})" &&
                     contents(backupToRestore(dir, {}, "Pixel", shared)) == R"({"n":"shared"})",
                 "never gives a phone another phone's backup");
    forgetBackupName(dir, "Pixel");
    check.expect(contents(backupToRestore(dir, newId, "Pixel", shared)) == R"({"n":"shared"})" &&
                     contents(backupToRestore(dir, pixelId, "Pixel", shared)) == R"({"n":"pixel"})",
                 "gives a removed phone's name to no new phone");
    return check.passed();
}

bool RemoteControlServer::checkConnections() {
    PlayerController player;
    LibraryController library;
    RemoteControlServer remote(&player, &library);
    remote.setCode("ABC234");
    SelfCheck check("Remote control connections");
    int nextCount = 0;
    connect(&remote, &RemoteControlServer::nextRequested, [&] { ++nextCount; });

    remote.setEnabled(true);
    // Phones pin the certificate; this only needs encryption.
    const auto exchange = [&](const QByteArray &request) {
        QSslSocket client;
        client.setPeerVerifyMode(QSslSocket::VerifyNone);
        QByteArray reply;
        QEventLoop loop;
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        connect(&client, &QSslSocket::encrypted, &loop, [&] { client.write(request); });
        connect(&client, &QTcpSocket::readyRead, &loop, [&] { reply += client.readAll(); });
        connect(&client, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
        client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), remote.m_server.serverPort());
        loop.exec();
        return reply;
    };
    const auto plainReply = [&] {
        QTcpSocket client;
        QByteArray reply;
        QEventLoop loop;
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        connect(&client, &QTcpSocket::readyRead, &loop, [&] { reply += client.readAll(); });
        connect(&client, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
        client.connectToHost(QHostAddress::LocalHost, remote.m_server.serverPort());
        client.write("GET /api/playback HTTP/1.1\r\n\r\n");
        loop.exec();
        return reply;
    };
    check.expect(!plainReply().contains("HTTP/1.1"), "refuses plain HTTP");
    const QByteArray reply = exchange("POST /api/playback HTTP/1.1\r\nAuthorization: Bearer ABC234\r\n"
                                      "Content-Length: 17\r\n\r\n"
                                      R"({"action":"next"})");
    check.expect(reply.startsWith("HTTP/1.1 200 OK"), "answers over HTTPS");
    check.expect(reply.endsWith(R"({"ok":true})"), "sends the answer's body");
    check.expect(nextCount == 1, "acts on a request over HTTPS");
    check.expect(
        exchange("POST /api/backup HTTP/1.1\r\nAuthorization: Bearer WRONG1\r\nContent-Length: 1000000\r\n\r\n")
            .startsWith("HTTP/1.1 401"),
        "refuses an unpaired upload before reading it");
    check.expect(exchange("POST /api/playback HTTP/1.1\r\nAuthorization: Bearer WRONG1\r\nContent-Length: 9\r\n\r\n")
                     .startsWith("HTTP/1.1 401"),
                 "counts a wrong code whose body never comes");
    const auto askToPair = [&](const QByteArray &code) {
        return exchange("POST /api/pair-request HTTP/1.1\r\nAuthorization: Bearer " + code +
                        "\r\nContent-Length: 1\r\n\r\n");
    };
    check.expect(askToPair("ABC234").isEmpty() && askToPair("WRONG1").isEmpty(),
                 "treats any code alike when a phone asks to pair");
    remote.setPartyMode(true);
    remote.m_partyGuests = {QVariantMap{{"name", "Sam"}, {"code", "GUEST2"}}};
    for (int i = 0; i < kMaxFailedAttempts; ++i)
        exchange("GET /api/playback HTTP/1.1\r\nAuthorization: Bearer WRONG1\r\n\r\n");
    check.expect(exchange("POST /api/playback HTTP/1.1\r\nAuthorization: Bearer ABC234\r\n"
                          "Content-Length: 1000000\r\n\r\n")
                     .startsWith("HTTP/1.1 429"),
                 "doesn't tell a locked out device which code is right");
    check.expect(exchange("POST /api/party/add HTTP/1.1\r\nAuthorization: Bearer GUEST2\r\n"
                          "Content-Length: 1\r\n\r\n")
                     .startsWith("HTTP/1.1 429"),
                 "doesn't tell a locked out device which guest code is right");
    remote.setPartyMode(false);

    const QHostAddress neighbour("192.168.1.30");
    const QJsonObject found = jsonOf(remote.discoveryReply(kDiscoveryProbe, neighbour));
    check.expect(found.value("port").toInt() == remote.m_server.serverPort(), "tells a phone the port");
    check.expect(!found.value("name").toString().isEmpty(), "tells a phone the computer's name");
    check.expect(remote.discoveryReply("HELLO", neighbour).isEmpty(), "ignores other datagrams");
    check.expect(remote.discoveryReply(kDiscoveryProbe, QHostAddress("8.8.8.8")).isEmpty(),
                 "ignores discovery from outside the network");
    remote.setEnabled(false);

    const QTemporaryDir streamDir;
    const QString streamPath = streamDir.filePath("stream-check.wav");
    {
        QFile streamSource(streamPath);
        check.expect(streamSource.open(QIODevice::WriteOnly) && streamSource.write("0123456789") == 10,
                     "writes the song it streams");
    }
    const auto streamed = [&](const QByteArray &range) {
        QTcpServer server;
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            Response response{200, {}, "audio/wav"};
            response.filePath = streamPath;
            streamFile(server.nextPendingConnection(), response.filePath, response.contentType, range);
        });
        QTcpSocket client;
        QByteArray streamedReply;
        QEventLoop loop;
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        connect(&client, &QTcpSocket::readyRead, &loop, [&] { streamedReply += client.readAll(); });
        connect(&client, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
        client.connectToHost(QHostAddress::LocalHost, server.serverPort());
        loop.exec();
        return streamedReply;
    };
    const QByteArray partial = streamed("bytes=2-5");
    check.expect(partial.startsWith("HTTP/1.1 206"), "answers a range with partial content");
    check.expect(partial.contains("Content-Range: bytes 2-5/10"), "names the range it sends");
    check.expect(partial.endsWith("\r\n\r\n2345"), "sends the range");
    const QByteArray whole = streamed({});
    check.expect(whole.startsWith("HTTP/1.1 200"), "answers without a range with the whole file");
    check.expect(whole.endsWith("\r\n\r\n0123456789"), "sends the whole file");
    const QByteArray tail = streamed("bytes=-3");
    check.expect(tail.contains("Content-Range: bytes 7-9/10"), "reads a range from the end");
    check.expect(tail.endsWith("\r\n\r\n789"), "sends the end of the file");
    const QByteArray openEnd = streamed("bytes=5-");
    check.expect(openEnd.contains("Content-Range: bytes 5-9/10"), "reads an open-ended range");
    check.expect(openEnd.endsWith("\r\n\r\n56789"), "sends to the end of the file");
    const QByteArray badEnd = streamed("bytes=5-x");
    check.expect(badEnd.startsWith("HTTP/1.1 200") && badEnd.endsWith("\r\n\r\n0123456789"),
                 "sends the whole file for a range it can't read");
    return check.passed();
}
