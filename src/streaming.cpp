#include "streaming.h"

#include "app_paths.h"
#include "app_settings.h"
#include "remote_tls.h"
#include "remote_track_model.h"
#include "credential_vault.h"
#include "image_cache.h"
#include "network_requests.h"
#include "streaming_protocols.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSslError>
#include <QStandardPaths>
#include <QTimer>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <optional>

#include <iostream>
#include <memory>

using namespace streaming::protocol;

namespace {

constexpr int kMaxArtDownloads = 6;
constexpr int kMaxArtBytes = 3 * 1024 * 1024;

void releaseArtworkDownload(QSet<QString> &pending, int &downloads, const QString &filePath) {
    if (pending.remove(filePath) && downloads > 0)
        --downloads;
}

} // namespace

StreamingController::StreamingController(const QString &settingsPath, QObject *parent)
    : QObject(parent), m_settingsPath(settingsPath), m_net(new QNetworkAccessManager(this)),
      m_jellyfinModel(new RemoteTrackModel("jellyfin", this)), m_subsonicModel(new RemoteTrackModel("subsonic", this)) {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    m_subsonicConnected = settings.value("stream/subsonicConnected", false).toBool();
    m_jellyfinConnected = settings.value("stream/jellyfinConnected", false).toBool();
    const QStringList stale = settings.value("stream/staleDownloads").toStringList();
    m_staleDownloads = QSet<QString>(stale.cbegin(), stale.cend());
    if (m_subsonicConnected && settings.value("stream/subsonicUrl").toString().isEmpty()) {
        m_subsonicConnected = false;
    }
    if (m_jellyfinConnected && settings.value("stream/jellyfinUrl").toString().isEmpty()) {
        m_jellyfinConnected = false;
    }
    const QJsonDocument cachedDocument =
        QJsonDocument::fromJson(SettingsController::loadDataFile("server-tracks", "stream/cachedTracks").toUtf8());
    if (cachedDocument.isArray()) {
        m_remoteTracks = cachedDocument.array().toVariantList();
        m_jellyfinModel->setTracks(m_remoteTracks);
        m_subsonicModel->setTracks(m_remoteTracks);
    }
    updateStatusTexts();
    // Rechecked on network changes.
    if (QNetworkInformation::loadDefaultBackend()) {
        connect(QNetworkInformation::instance(), &QNetworkInformation::reachabilityChanged, this,
                &StreamingController::checkServerAddresses);
        connect(QNetworkInformation::instance(), &QNetworkInformation::isMeteredChanged, this,
                &StreamingController::downloadNext);
    }
    // A failing server may answer at its other address.
    connect(this, &StreamingController::serverFailed, this, &StreamingController::checkServerAddresses);
    checkServerAddresses();
    countDownloads();
}

QString StreamingController::serverBase(const QString &protocol) const {
    const QString active = m_activeBase.value(protocol);
    if (!active.isEmpty())
        return active;
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    return settings.value("stream/" + protocol + "Url").toString();
}

QNetworkRequest StreamingController::jellyfinRequest(const QUrl &url, const QString &token) {
    QNetworkRequest request(url);
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    const QByteArray header = jellyfinAuthHeader(deviceId(), token).toUtf8();
    request.setRawHeader("Authorization", header);
    request.setRawHeader("X-Emby-Authorization", header);
    if (!token.isEmpty())
        request.setRawHeader("X-Emby-Token", token.toUtf8());
    return request;
}

SubsonicAuth StreamingController::savedSubsonicAuth() const {
    CredentialVault vault;
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const QString base = settings.value("stream/subsonicUrl").toString();
    const auto load = [&](const QString &name) {
        const QString stored = vault.loadSecret(name);
        const QString secret = subsonicSecretFor(stored, base);
        // Old sign-ins bind to the first server they're used with.
        if (!base.isEmpty() && !secret.isEmpty() && secret == stored)
            vault.saveSecret(name, boundSubsonicSecret(base, secret));
        return secret;
    };
    const QString key = load("subsonicKey");
    if (!key.isEmpty())
        return subsonicKeyAuth(key);
    const QString password = load("subsonic");
    if (password.isEmpty())
        return {};
    return subsonicPasswordAuth(settings.value("stream/subsonicUsername").toString(), password);
}

QUrl StreamingController::signedSubsonicUrl(const QString &endpoint,
                                            const QList<QPair<QString, QString>> &extra) const {
    const QString base = serverBase(QStringLiteral("subsonic"));
    const SubsonicAuth auth = savedSubsonicAuth();
    if (base.isEmpty() || auth.isEmpty())
        return {};
    return subsonicUrl(base, endpoint, auth, extra);
}

// Saved on the server so another device can continue. Only server songs, first 200, to keep the request short.
void StreamingController::saveServerQueue(const QStringList &filePaths, const QString &currentPath, qint64 positionMs) {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (blackoutEnabled() || !currentPath.startsWith("subsonic:") ||
        !settings.value("stream/subsonicConnected", false).toBool())
        return;
    QList<QPair<QString, QString>> extra;
    for (const QString &path : filePaths) {
        if (path.startsWith("subsonic:") && extra.size() < 200)
            extra.append({"id", path.mid(9)});
    }
    extra.append({{"current", currentPath.mid(9)}, {"position", QString::number(qMax<qint64>(0, positionMs))}});
    const QUrl url = signedSubsonicUrl("savePlayQueue.view", extra);
    if (url.isEmpty())
        return;
    QNetworkRequest request(url);
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

// Ignores queues this app saved.
void StreamingController::checkServerQueue() {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const QUrl url = signedSubsonicUrl("getPlayQueue.view");
    if (blackoutEnabled() || url.isEmpty() || !settings.value("stream/subsonicConnected", false).toBool())
        return;
    QNetworkRequest request(url);
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request));
    // Dropped if the account signed out since.
    connect(reply, &QNetworkReply::finished, this, [this, reply, connection = m_subConnectToken] {
        reply->deleteLater();
        const QJsonObject queue = parseSubsonicBody(reply->readAll()).value("playQueue").toObject();
        const QString from = queue.value("changedBy").toString();
        if (connection != m_subConnectToken || blackoutEnabled() || reply->error() != QNetworkReply::NoError ||
            from.isEmpty() || isThisSubsonicClient(from))
            return;
        QStringList paths;
        for (const QJsonValue &entry : jsonArrayTolerant(queue, "entry"))
            paths.append("subsonic:" + entry.toObject().value("id").toVariant().toString());
        const QString current = queue.value("current").toVariant().toString();
        if (!paths.isEmpty() && !current.isEmpty())
            emit serverQueueFound(paths, "subsonic:" + current, queue.value("position").toVariant().toLongLong(), from);
    });
}

int StreamingController::streamLimitKbps() const {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const bool metered = QNetworkInformation::instance() && QNetworkInformation::instance()->isMetered();
    return settings.value(metered ? "stream/meteredQualityKbps" : "stream/qualityKbps", 0).toInt();
}

void StreamingController::setStreamQuality(bool metered, int kbps) {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.setValue(metered ? "stream/meteredQualityKbps" : "stream/qualityKbps", kbps);
}

// Held until sign-in succeeds, or the saved credentials would go to whatever answers there.
bool StreamingController::setAwayUrl(const QString &protocol, const QString &url) {
    const QString normalized = normalizeServerUrl(url, protocol == u"jellyfin" ? 8096 : 4533);
    if (normalized.isEmpty() && !url.trimmed().isEmpty())
        return false;
    m_pendingAwayUrls.insert(protocol, normalized);
    return true;
}

void StreamingController::saveAwayUrl(const QString &protocol, QSettings &settings) {
    if (!m_pendingAwayUrls.contains(protocol))
        return;
    const QString away = m_pendingAwayUrls.take(protocol);
    if (away.isEmpty())
        settings.remove("stream/" + protocol + "AwayUrl");
    else
        settings.setValue("stream/" + protocol + "AwayUrl", away);
}

bool StreamingController::hasOtherAddress(const QString &filePath) const {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    return isRemotePath(filePath) && !blackoutEnabled() &&
           !settings.value("stream/" + filePath.section(':', 0, 0) + "AwayUrl").toString().isEmpty();
}

// Nothing answering keeps the current address. A Subsonic server has no ID to check, so a secure address is tried
// before a plain one, which would otherwise get the sign-in on networks that aren't home.
void StreamingController::checkServerAddresses() {
    if (blackoutEnabled())
        return;
    checkServerAddress(QStringLiteral("subsonic"));
    checkServerAddress(QStringLiteral("jellyfin"));
}

void StreamingController::tryOtherAddress(const QString &filePath) {
    const QString protocol = filePath.section(':', 0, 0);
    checkServerAddress(protocol, withoutTrailingSlashes(serverBase(protocol)));
}

// An address that just failed goes last, as it can still answer the check.
void StreamingController::checkServerAddress(const QString &protocol, const QString &failed) {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const QString home = withoutTrailingSlashes(settings.value("stream/" + protocol + "Url").toString());
    const QString away = settings.value("stream/" + protocol + "AwayUrl").toString();
    if (home.isEmpty() || away.isEmpty() || !settings.value("stream/" + protocol + "Connected", false).toBool()) {
        ++m_addressChecks[protocol];
        m_activeBase.remove(protocol);
        emit addressChecked(protocol, false);
        return;
    }
    QStringList candidates{home, away};
    std::stable_sort(candidates.begin(), candidates.end(), [&](const QString &a, const QString &b) {
        const bool secureA = QUrl(a).scheme() == u"https";
        if (protocol == u"subsonic" && secureA != (QUrl(b).scheme() == u"https"))
            return secureA;
        if (a == failed || b == failed)
            return b == failed;
        return isPrivateOrLocalHost(QUrl(a).host()) && !isPrivateOrLocalHost(QUrl(b).host());
    });
    probeServerAddress(protocol, candidates, ++m_addressChecks[protocol]);
}

namespace {
// Old sign-ins saved no ID, so a plain address is trusted only if already in use.
bool isSavedJellyfin(const QString &known, const QString &id, const QString &base, const QString &inUse) {
    if (known.isEmpty())
        return QUrl(base).scheme() == u"https" || base == inUse;
    return id == known;
}
} // namespace

void StreamingController::probeServerAddress(const QString &protocol, const QStringList &candidates, quint64 check) {
    if (check != m_addressChecks.value(protocol))
        return;
    if (blackoutEnabled() || candidates.isEmpty()) {
        emit addressChecked(protocol, false);
        return;
    }
    const QString base = candidates.first();
    // The body is checked because a home address elsewhere can be a router.
    QNetworkRequest request(QUrl(base + (protocol == u"jellyfin" ? "/System/Info/Public" : "/rest/ping.view")));
    request.setTransferTimeout(4000);
    QNetworkReply *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, protocol, candidates, check, base] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        bool answered = body.contains(protocol == u"jellyfin" ? "\"ServerName\"" : "subsonic-response");
        if (check != m_addressChecks.value(protocol))
            return;
        if (answered && protocol == u"jellyfin") {
            // Credentials only go to the same server.
            QSettings settings(m_settingsPath, QSettings::IniFormat);
            const QString id = QJsonDocument::fromJson(body).object().value("Id").toString();
            const QString known = settings.value("stream/jellyfinServerId").toString();
            if (known.isEmpty() && QUrl(base).scheme() == u"https")
                settings.setValue("stream/jellyfinServerId", id);
            answered = isSavedJellyfin(known, id, base, withoutTrailingSlashes(serverBase(protocol)));
        }
        if (!answered) {
            probeServerAddress(protocol, candidates.mid(1), check);
            return;
        }
        const bool switched = withoutTrailingSlashes(serverBase(protocol)) != base;
        m_activeBase.insert(protocol, base);
        emit addressChecked(protocol, true);
        // Covers linked to the other address, so refetch the library.
        if (switched)
            refreshLibrary();
    });
}

bool StreamingController::isRemotePath(const QString &filePath) {
    return filePath.startsWith("subsonic:") || filePath.startsWith("jellyfin:");
}

bool StreamingController::blackoutEnabled() const {
    return SettingsController::globalValue("network/offlineBlackout", false).toBool();
}

QString StreamingController::deviceId() {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    QString id = settings.value("stream/deviceId").toString();
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue("stream/deviceId", id);
        settings.sync();
    }
    return id;
}

void StreamingController::setRemoteTracks(const QVariantList &tracks) {
    m_remoteTracks = tracks;
    SettingsController::saveDataFile(
        "server-tracks", QString::fromUtf8(QJsonDocument::fromVariant(tracks).toJson(QJsonDocument::Compact)),
        "stream/cachedTracks");
    m_jellyfinModel->setTracks(tracks);
    m_subsonicModel->setTracks(tracks);
    emit remoteTracksChanged();
    updateStatusTexts();
}

void StreamingController::replaceProviderTracks(const QString &prefix, const QVariantList &tracks) {
    QSet<QString> replacementArtPaths;
    for (const QVariant &track : tracks) {
        const QVariantMap map = track.toMap();
        if (!map.value("remoteArtId").toString().isEmpty())
            replacementArtPaths.insert(map.value("filePath").toString());
    }

    QVariantList kept;
    kept.reserve(m_remoteTracks.size() + tracks.size());
    for (const QVariant &track : m_remoteTracks) {
        const QString path = track.toMap().value("filePath").toString();
        if (!path.startsWith(prefix)) {
            kept.append(track);
            continue;
        }
        m_remoteArt.remove(path);
        if (!replacementArtPaths.contains(path)) {
            m_remoteArtSource.remove(path);
            releaseArtworkDownload(m_remoteArtPending, m_remoteArtDownloads, path);
        }
    }
    kept += tracks;
    setRemoteTracks(kept);
}

void StreamingController::removeProviderTracks(const QString &prefix) {
    replaceProviderTracks(prefix, {});
}

void StreamingController::setStatus(const QString &protocol, bool connected, const QString &status) {
    if (protocol == "subsonic") {
        m_subsonicConnected = connected;
        m_subsonicStatus = status;
    } else {
        m_jellyfinConnected = connected;
        m_jellyfinStatus = status;
    }
    emit statusChanged();
}

void StreamingController::setRemoteLibraryLoading(bool loading) {
    if (m_refreshing == loading)
        return;
    m_refreshing = loading;
    emit remoteLibraryLoadingChanged();
}

void StreamingController::updateStatusTexts() {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    int subCount = 0;
    int jellyCount = 0;
    for (const QVariant &track : m_remoteTracks) {
        const QString path = track.toMap().value("filePath").toString();
        if (path.startsWith("subsonic:")) {
            ++subCount;
        } else if (path.startsWith("jellyfin:")) {
            ++jellyCount;
        }
    }
    if (m_subsonicConnected) {
        const QString user = settings.value("stream/subsonicUsername").toString();
        m_subsonicStatus = tr("%1 · %n song(s)", "", subCount).arg(user.isEmpty() ? tr("Connected") : user);
    }
    if (m_jellyfinConnected) {
        const QString user = settings.value("stream/jellyfinUsername").toString();
        m_jellyfinStatus = tr("%1 · %n song(s)", "", jellyCount).arg(user.isEmpty() ? tr("Connected") : user);
    }
    if (m_subsonicStatus.isEmpty()) {
        m_subsonicStatus = tr("Not connected");
    }
    if (m_jellyfinStatus.isEmpty()) {
        m_jellyfinStatus = tr("Not connected");
    }
    emit statusChanged();
}

namespace {
bool sameServer(const QUrl &a, const QUrl &b) {
    return a.host().compare(b.host(), Qt::CaseInsensitive) == 0 && a.port(443) == b.port(443);
}

// Same certificate at both addresses.
bool isServerAddress(const QSettings &settings, const QString &service, const QUrl &url) {
    for (const QString &key : {QStringLiteral("Url"), QStringLiteral("AwayUrl")}) {
        const QUrl address(settings.value("stream/" + service + key).toString());
        if (address.isValid() && !address.host().isEmpty() && sameServer(address, url))
            return true;
    }
    return false;
}

bool trustsSavedServer(const QSettings &settings, const QString &service, const QUrl &url) {
    return settings.value("stream/" + service + "TrustCert", false).toBool() && isServerAddress(settings, service, url);
}

// Only issuer errors can be set aside.
std::optional<QList<QSslError>> ignorableErrors(const QList<QSslError> &errors) {
    QList<QSslError> ignorable;
    for (const auto &err : errors) {
        switch (err.error()) {
        case QSslError::SelfSignedCertificate:
        case QSslError::SelfSignedCertificateInChain:
        case QSslError::UnableToGetLocalIssuerCertificate:
        case QSslError::UnableToVerifyFirstCertificate:
        case QSslError::CertificateUntrusted:
            ignorable.append(err);
            break;
        default:
            return std::nullopt;
        }
    }
    return ignorable;
}
} // namespace

QNetworkReply *StreamingController::trackReply(QNetworkReply *reply, bool allowSelfSigned, bool deadline) {
    if (!reply) {
        return nullptr;
    }
    const QUrl originalUrl = reply->url();
    const QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (allowSelfSigned || trustsSavedServer(settings, "subsonic", originalUrl) ||
        trustsSavedServer(settings, "jellyfin", originalUrl)) {
        connect(reply, &QNetworkReply::sslErrors, this,
                [this, reply, originalUrl, allowSelfSigned](const QList<QSslError> &errors) {
                    handleSslErrors(reply, originalUrl, allowSelfSigned, errors);
                });
    }
    m_pendingReplies.append(QPointer<QNetworkReply>(reply));
    if (deadline) {
        QTimer::singleShot(streaming::detail::requestTimeoutMs, reply, [reply] {
            if (reply && reply->isRunning()) {
                reply->abort();
            }
        });
    }
    connect(
        reply, &QNetworkReply::finished, this,
        [this, reply] {
            m_pendingReplies.removeAll(reply);
            reply->deleteLater();
        },
        Qt::QueuedConnection);
    return reply;
}

void StreamingController::handleSslErrors(QNetworkReply *reply, const QUrl &originalUrl, bool allowSelfSigned,
                                          const QList<QSslError> &errors) {
    const QUrl currentUrl = reply->url();
    const bool sameOrigin = currentUrl.scheme() == originalUrl.scheme() && sameServer(currentUrl, originalUrl);
    QSslCertificate peerCert = reply->sslConfiguration().peerCertificate();
    if (peerCert.isNull() && !errors.isEmpty()) {
        peerCert = errors.first().certificate();
    }
    // Approving a certificate that stays refused would be pointless.
    const std::optional<QList<QSslError>> ignorable = ignorableErrors(errors);
    if (ignorable && !ignorable->isEmpty() && acceptsCertificate(currentUrl, peerCert, sameOrigin && allowSelfSigned)) {
        reply->ignoreSslErrors(*ignorable);
    }
}

bool StreamingController::acceptsCertificate(const QUrl &url, const QSslCertificate &cert, bool connecting) {
    // Replaced only after a disconnect clears it.
    if (!connecting || hasPinnedCertificate(m_settingsPath, url)) {
        return isServerCertTrusted(url, cert);
    }
    if (cert.isNull()) {
        return false;
    }
    // While connecting, only the approved certificate is taken.
    const QByteArray digestBytes = cert.digest(QCryptographicHash::Sha256);
    const QString digest = QString::fromLatin1(digestBytes.toHex());
    const QString hostKey = QString("%1:%2").arg(url.host().toLower()).arg(url.port(443));
    if (!m_pendingCertDigests.contains(hostKey)) {
        if (digest != m_approvedCertDigest) {
            emit certificateApprovalNeeded(url.host(), QString::fromLatin1(digestBytes.toHex(':').toUpper()), url);
            return false;
        }
        m_pendingCertDigests.insert(hostKey, digest);
        return true;
    }
    return m_pendingCertDigests.value(hostKey).compare(digest, Qt::CaseInsensitive) == 0;
}

void StreamingController::approveCertificate(const QString &fingerprint) {
    m_approvedCertDigest = QString(fingerprint).remove(':').toLower();
}

bool StreamingController::checkGoneServerSongs() {
    const QTemporaryDir dir;
    StreamingController streaming(dir.filePath("s.ini"));
    const bool unknown = !streaming.serverSongGone(QStringLiteral("jellyfin:home/item2"));
    const QVariantList list{QVariantMap{{"filePath", QStringLiteral("jellyfin:Home/Item1")}}};
    streaming.rememberCompleteList(QStringLiteral("jellyfin"), list, true);
    const bool complete = streaming.serverSongGone(QStringLiteral("jellyfin:home/item2")) &&
                          !streaming.serverSongGone(QStringLiteral("jellyfin:home/item1")) &&
                          !streaming.serverSongGone(QStringLiteral("subsonic:item2"));
    streaming.rememberCompleteList(QStringLiteral("jellyfin"), list, false);
    return unknown && complete && !streaming.serverSongGone(QStringLiteral("jellyfin:home/item2"));
}

bool StreamingController::checkFetchedListAge() {
    const QTemporaryDir dir;
    StreamingController streaming(dir.filePath("s.ini"));
    streaming.setServerFavorite(QStringLiteral("subsonic:item1"), false);
    const bool otherServer = streaming.fetchedListCurrent(QStringLiteral("jellyfin")) && !streaming.m_refreshQueued;
    streaming.setServerFavorite(QStringLiteral("jellyfin:item1"), false);
    const bool fetchesAgain = !streaming.fetchedListCurrent(QStringLiteral("jellyfin")) && streaming.m_refreshQueued;
    streaming.m_refreshQueued = false;
    const bool onlyOnce = !streaming.fetchedListCurrent(QStringLiteral("jellyfin")) && !streaming.m_refreshQueued;
    return otherServer && fetchesAgain && onlyOnce;
}

bool StreamingController::checkCertificateApproval() {
    const QTemporaryDir dir;
    StreamingController streaming(dir.filePath("s.ini"));
    // Any self-signed certificate will do.
    const QSslCertificate certificate = remoteTlsConfiguration().localCertificate();
    const QUrl server("https://m.example.com/rest/ping.view");
    QString asked;
    int asks = 0;
    connect(&streaming, &StreamingController::certificateApprovalNeeded, &streaming,
            [&](const QString &, const QString &fingerprint) {
                asked = fingerprint;
                ++asks;
            });
    const auto connects = [&] { return streaming.acceptsCertificate(server, certificate, true); };
    const bool stopped = !connects() && asks == 1 && asked.count(':') == 31;
    streaming.approveCertificate("AB:12");
    const bool stillStopped = !connects() && asks == 2;
    streaming.approveCertificate(asked);
    const bool accepted = connects() && connects() && asks == 2;
    streaming.m_pendingCertDigests.insert("m.example.com:443", "ab12");
    const bool changedRefused = !connects() && asks == 2;
    const bool onlyWhileConnecting = !streaming.acceptsCertificate(server, certificate, false) && asks == 2;
    const bool matchesAttempt = streaming.isSameServer("subsonic", "https://M.example.com/", server) &&
                                !streaming.isSameServer("subsonic", "https://other.example.com", server) &&
                                !streaming.isSameServer("jellyfin", "https://m.example.com:8920", server);
    return !certificate.isNull() && matchesAttempt && stopped && stillStopped && accepted && changedRefused &&
           onlyWhileConnecting;
}

bool StreamingController::isServerCertTrusted(const QUrl &url, const QSslCertificate &cert) const {
    if (url.scheme() != QLatin1String("https") || cert.isNull()) {
        return false;
    }
    const QString certDigest = QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex());
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    for (const QString &provider : {QStringLiteral("subsonic"), QStringLiteral("jellyfin")}) {
        const QString storedDigest = settings.value("stream/" + provider + "CertDigest").toString();
        if (trustsSavedServer(settings, provider, url) && !storedDigest.isEmpty() &&
            storedDigest.compare(certDigest, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

// From the signing-in connection, as a reused one doesn't show its certificate again.
void StreamingController::saveCertificate(const QString &protocol, const QString &base, QNetworkReply *reply,
                                          bool trustCert, QSettings &settings) {
    const QString key = "stream/" + protocol + "CertDigest";
    const QSslCertificate certificate = reply->sslConfiguration().peerCertificate();
    if (!trustCert)
        settings.remove(key);
    else if (!certificate.isNull() && sameServer(reply->url(), QUrl(base)))
        settings.setValue(key, QString::fromLatin1(certificate.digest(QCryptographicHash::Sha256).toHex()));
}

bool StreamingController::hasPinnedCertificate(const QString &settingsPath, const QUrl &url) {
    QSettings settings(settingsPath, QSettings::IniFormat);
    for (const QString &provider : {QStringLiteral("subsonic"), QStringLiteral("jellyfin")}) {
        if (isServerAddress(settings, provider, url) &&
            !settings.value("stream/" + provider + "CertDigest").toString().isEmpty())
            return true;
    }
    return false;
}

QString StreamingController::friendlyError(QNetworkReply *reply, const QString &fallback) {
    if (!reply) {
        return fallback;
    }
    switch (reply->error()) {
    case QNetworkReply::HostNotFoundError:
        return tr("Couldn't find that server. Check the URL.");
    case QNetworkReply::ConnectionRefusedError:
        return tr("Couldn't reach the server. Check the URL and that it's running.");
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError:
        return tr("The server took too long to respond. Check the URL and your connection.");
    case QNetworkReply::SslHandshakeFailedError:
        return tr("The server certificate isn't trusted. Self-signed certificates need manual trust.");
    case QNetworkReply::AuthenticationRequiredError:
        return tr("Wrong username or password.");
    case QNetworkReply::ContentAccessDenied:
    case QNetworkReply::ContentOperationNotPermittedError:
        return tr("Access denied. Check the username and password.");
    case QNetworkReply::ContentNotFoundError:
        return tr("Server endpoint not found. Check the URL and server type.");
    case QNetworkReply::NoError:
        return fallback;
    default:
        return fallback;
    }
}

void StreamingController::beginRefresh() {
    if (blackoutEnabled()) {
        setRemoteTracks(downloadedTracks());
        return;
    }
    CredentialVault vault;
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const bool wantSubsonic = settings.value("stream/subsonicConnected", false).toBool() &&
                              !settings.value("stream/subsonicUrl").toString().isEmpty();
    const bool wantJellyfin = settings.value("stream/jellyfinConnected", false).toBool() &&
                              !settings.value("stream/jellyfinUrl").toString().isEmpty();
    if (!wantSubsonic && !wantJellyfin) {
        setRemoteTracks({});
        return;
    }
    if (m_refreshing) {
        m_refreshQueued = true;
        return;
    }
    setRemoteLibraryLoading(true);
    if (!wantSubsonic) {
        removeProviderTracks("subsonic:");
    }
    if (!wantJellyfin) {
        removeProviderTracks("jellyfin:");
    }
    m_pendingStages = 0;
    m_subsonicRefreshActive = false;
    m_jellyfinRefreshActive = false;
    if (wantSubsonic) {
        const SubsonicAuth auth = savedSubsonicAuth();
        if (auth.isEmpty()) {
            const QString message = CredentialVault::unavailable()
                                        ? tr("The system keyring isn't available, so the saved sign-in can't be read. "
                                             "Unlock it, then restart CassetteCat.")
                                        : tr("Saved password is missing. Connect again.");
            setStatus("subsonic", false, message);
            emit serverFailed("subsonic", message);
        } else {
            m_subsonicRefreshActive = true;
            m_subsonicFavoriteMark = m_subsonicFavoriteChanges;
            ++m_pendingStages;
            refreshSubsonic(serverBase(QStringLiteral("subsonic")), auth, ++m_subsonicRefreshToken);
        }
    }
    if (wantJellyfin) {
        const QString token = vault.loadSecret("jellyfin");
        const QString userId = settings.value("stream/jellyfinUserId").toString();
        if (token.isEmpty() || userId.isEmpty()) {
            const QString message = CredentialVault::unavailable()
                                        ? tr("The system keyring isn't available, so the saved sign-in can't be read. "
                                             "Unlock it, then restart CassetteCat.")
                                        : tr("Saved login is missing. Connect again.");
            setStatus("jellyfin", false, message);
            emit serverFailed("jellyfin", message);
        } else {
            m_jellyfinRefreshActive = true;
            m_jellyfinFavoriteMark = m_jellyfinFavoriteChanges;
            ++m_pendingStages;
            refreshJellyfin(serverBase(QStringLiteral("jellyfin")), userId, token, ++m_jellyfinRefreshToken);
        }
    }
    if (m_pendingStages == 0) {
        setRemoteLibraryLoading(false);
    }
}

void StreamingController::refreshLibrary() {
    beginRefresh();
}

void StreamingController::finishRefreshStage(const QString &provider) {
    if (provider == "subsonic")
        m_subsonicRefreshActive = false;
    else if (provider == "jellyfin")
        m_jellyfinRefreshActive = false;
    if (m_pendingStages > 0)
        --m_pendingStages;
    if (m_pendingStages == 0) {
        if (m_refreshQueued) {
            m_refreshQueued = false;
            m_refreshing = false;
            beginRefresh();
        } else {
            setRemoteLibraryLoading(false);
        }
    }
}

void StreamingController::askToSignInAgain(const QString &protocol) {
    const QString message = tr("Your sign-in no longer works. Sign in again.");
    setStatus(protocol, false, message);
    emit serverFailed(protocol, message);
    emit signInExpired(protocol);
    finishRefreshStage(protocol);
}

void StreamingController::cancelPendingRequests() {
    cancelJellyfinQuickConnect();
    ++m_subConnectToken;
    ++m_jellyConnectToken;
    ++m_subsonicRefreshToken;
    ++m_jellyfinRefreshToken;
    m_subsonicRefreshActive = false;
    m_jellyfinRefreshActive = false;
    setRemoteLibraryLoading(false);
    m_refreshQueued = false;
    m_pendingStages = 0;
    cancelNetworkReplies(m_pendingReplies);
}

void StreamingController::setBlackoutEnabled(bool enabled) {
    if (!enabled) {
        downloadNext();
        // Blackout dropped the server songs and where their covers come from.
        if (subsonicConnected() || jellyfinConnected())
            refreshLibrary();
        return;
    }
    if (m_download)
        stopDownload();

    cancelPendingRequests();
    m_remoteArt.clear();
    m_remoteArtSource.clear();
    m_remoteArtFailedAt.clear();
    m_remoteArtPending.clear();
    m_remoteArtDownloads = 0;
    setRemoteTracks(downloadedTracks());
    emit downloadsChanged();
}

// An incomplete list forgets the last complete one too, as songs added since would look gone.
void StreamingController::rememberCompleteList(const QString &protocol, const QVariantList &tracks, bool complete) {
    if (!complete) {
        m_completeServerPaths.remove(protocol);
        return;
    }
    QSet<QString> paths;
    for (const QVariant &track : tracks)
        paths.insert(track.toMap().value("filePath").toString().toLower());
    m_completeServerPaths.insert(protocol, paths);
}

bool StreamingController::serverSongGone(const QString &filePath) const {
    const QString protocol = filePath.section(u':', 0, 0).toLower();
    const auto list = m_completeServerPaths.constFind(protocol);
    return list != m_completeServerPaths.cend() && !list->contains(filePath.toLower());
}

void StreamingController::disconnectServer(const QString &protocol) {
    m_approvedCertDigest.clear();
    m_completeServerPaths.remove(protocol);
    CredentialVault vault;
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (protocol == "subsonic") {
        ++m_subConnectToken;
        ++m_subsonicRefreshToken;
        vault.clearSecret("subsonic");
        vault.clearSecret("subsonicKey");
        settings.setValue("stream/subsonicConnected", false);
        settings.remove("stream/subsonicCertDigest");
        setStatus("subsonic", false, tr("Not connected"));
        if (m_subsonicRefreshActive)
            finishRefreshStage("subsonic");
        removeProviderTracks("subsonic:");
        removeProviderDownloads("subsonic:");
    } else if (protocol == "jellyfin") {
        cancelJellyfinQuickConnect();
        // Best effort, if the server is reachable.
        const QString token = vault.loadSecret("jellyfin");
        if (!blackoutEnabled() && !token.isEmpty()) {
            QNetworkReply *reply = trackReply(
                m_net->post(jellyfinRequest(QUrl(serverBase("jellyfin") + "/Sessions/Logout"), token), QByteArray()));
            // Removed below before this connects, so kept for this request.
            const QString digest = settings.value("stream/jellyfinCertDigest").toString();
            connect(reply, &QNetworkReply::sslErrors, reply, [reply, digest](const QList<QSslError> &errors) {
                const QByteArray shown = reply->sslConfiguration().peerCertificate().digest(QCryptographicHash::Sha256);
                const std::optional<QList<QSslError>> ignorable = ignorableErrors(errors);
                if (ignorable && !digest.isEmpty() && digest == QString::fromLatin1(shown.toHex()))
                    reply->ignoreSslErrors(*ignorable);
            });
        }
        ++m_jellyConnectToken;
        ++m_jellyfinRefreshToken;
        vault.clearSecret("jellyfin");
        settings.setValue("stream/jellyfinConnected", false);
        settings.remove("stream/jellyfinCertDigest");
        settings.remove("stream/jellyfinServerId");
        setStatus("jellyfin", false, tr("Not connected"));
        if (m_jellyfinRefreshActive)
            finishRefreshStage("jellyfin");
        removeProviderTracks("jellyfin:");
        removeProviderDownloads("jellyfin:");
    }
    settings.sync();
    emit serverAccountChanged(protocol);
}

// A list from before a like changed is fetched again once rather than reconciled. A change during that fetch too waits
// for the next refresh, so resent likes can't keep refreshing.
bool StreamingController::fetchedListCurrent(const QString &protocol) {
    const bool subsonic = protocol == u"subsonic";
    const bool current = subsonic ? m_subsonicFavoriteChanges == m_subsonicFavoriteMark
                                  : m_jellyfinFavoriteChanges == m_jellyfinFavoriteMark;
    bool &again = subsonic ? m_subsonicFetchAgain : m_jellyfinFetchAgain;
    if (!current && !again)
        m_refreshQueued = true;
    again = !current && !again;
    return current;
}

void StreamingController::setServerFavorite(const QString &filePath, bool favorite) {
    if (filePath.startsWith(u"subsonic:", Qt::CaseInsensitive))
        ++m_subsonicFavoriteChanges;
    else if (filePath.startsWith(u"jellyfin:", Qt::CaseInsensitive))
        ++m_jellyfinFavoriteChanges;
    if (blackoutEnabled()) {
        emit serverFavoriteFailed(filePath);
        return;
    }
    CredentialVault vault;
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (filePath.startsWith("subsonic:") && settings.value("stream/subsonicConnected", false).toBool()) {
        const QUrl url = signedSubsonicUrl(favorite ? "star.view" : "unstar.view", {{"id", filePath.mid(9)}});
        if (url.isEmpty()) {
            emit serverFavoriteFailed(filePath);
            return;
        }
        QNetworkRequest request(url);
        request.setTransferTimeout(streaming::detail::requestTimeoutMs);
        QNetworkReply *reply = trackReply(m_net->get(request));
        connect(reply, &QNetworkReply::finished, this, [=, this] {
            const QJsonObject response = parseSubsonicBody(reply->readAll());
            if (response.contains("_error") || reply->error() != QNetworkReply::NoError) {
                emit serverFavoriteFailed(filePath);
            }
        });
        return;
    }
    if (filePath.startsWith("jellyfin:") && settings.value("stream/jellyfinConnected", false).toBool()) {
        const QString token = vault.loadSecret("jellyfin");
        const QString userId = settings.value("stream/jellyfinUserId").toString();
        if (token.isEmpty() || userId.isEmpty()) {
            emit serverFavoriteFailed(filePath);
            return;
        }
        const QString base = serverBase(QStringLiteral("jellyfin"));
        const QNetworkRequest request =
            jellyfinRequest(QUrl(base + "/Users/" + QUrl::toPercentEncoding(userId) + "/FavoriteItems/" +
                                 QUrl::toPercentEncoding(filePath.mid(9))),
                            token);
        QNetworkReply *reply =
            favorite ? trackReply(m_net->post(request, QByteArray())) : trackReply(m_net->deleteResource(request));
        connect(reply, &QNetworkReply::finished, this, [=, this] {
            if (reply->error() != QNetworkReply::NoError) {
                emit serverFavoriteFailed(filePath);
            }
        });
        return;
    }
}

namespace {
QString lyricLine(const QString &text, qint64 startMs, bool timed) {
    if (!timed || startMs < 0)
        return text + QLatin1Char('\n');
    return QString("[%1:%2.%3]%4\n")
        .arg(startMs / 60000, 2, 10, QLatin1Char('0'))
        .arg((startMs / 1000) % 60, 2, 10, QLatin1Char('0'))
        .arg((startMs % 1000) / 10, 2, 10, QLatin1Char('0'))
        .arg(text);
}

// Timed lyrics first, else plain. A positive offset shows them sooner.
QString subsonicLyricsText(const QJsonObject &response) {
    const QJsonArray all = response.value("lyricsList").toObject().value("structuredLyrics").toArray();
    QJsonObject chosen;
    for (const QJsonValue &value : all) {
        const QJsonObject lyrics = value.toObject();
        if (lyrics.value("line").toArray().isEmpty())
            continue;
        if (chosen.isEmpty() || (lyrics.value("synced").toBool() && !chosen.value("synced").toBool()))
            chosen = lyrics;
    }
    const bool timed = chosen.value("synced").toBool();
    const qint64 offset = chosen.value("offset").toInteger();
    QString result;
    for (const QJsonValue &value : chosen.value("line").toArray()) {
        const QJsonObject line = value.toObject();
        const QString text = line.value("value").toString();
        if (!text.trimmed().isEmpty())
            result += lyricLine(
                text, line.contains("start") ? qMax<qint64>(0, line.value("start").toInteger() - offset) : -1, timed);
    }
    return result.trimmed();
}
} // namespace

void StreamingController::fetchSoundsAlike(const QString &filePath) {
    if (!filePath.startsWith("subsonic:") || blackoutEnabled())
        return;
    const QUrl url = signedSubsonicUrl("getSonicSimilarTracks.view", {{"id", filePath.mid(9)}, {"count", "50"}});
    if (url.isEmpty())
        return;
    // The transfer timeout only counts idle time.
    QNetworkReply *reply = trackReply(m_net->get(QNetworkRequest(url)));
    QTimer::singleShot(2000, reply, &QNetworkReply::abort);
    QElapsedTimer elapsed;
    elapsed.start();
    connect(reply, &QNetworkReply::finished, this, [this, reply, filePath, elapsed, connection = m_subConnectToken] {
        // The abort can run late, so late replies are dropped here too.
        if (reply->error() != QNetworkReply::NoError || connection != m_subConnectToken || elapsed.hasExpired(2000))
            return;
        QVariantMap scores;
        for (const QJsonValue &value : jsonArrayTolerant(parseSubsonicBody(reply->readAll()), "sonicMatch")) {
            const QJsonObject match = value.toObject();
            const QString id = match.value("entry").toObject().value("id").toString();
            // A server that can't score sends -1.
            if (!id.isEmpty())
                scores.insert("subsonic:" + id, qMax(0.0, match.value("similarity").toDouble()));
        }
        if (!scores.isEmpty())
            emit soundsAlikeFound(filePath, scores);
    });
}

void StreamingController::fetchServerLyrics(const QString &filePath, const QString &remoteId) {
    if (remoteId.isEmpty() || blackoutEnabled())
        emit serverLyricsFetched(filePath, QString(), QString());
    else if (filePath.startsWith("jellyfin:"))
        fetchJellyfinLyrics(filePath, remoteId);
    else if (filePath.startsWith("subsonic:"))
        fetchSubsonicLyrics(filePath, remoteId);
    else
        emit serverLyricsFetched(filePath, QString(), QString());
}

void StreamingController::fetchJellyfinLyrics(const QString &filePath, const QString &remoteId) {
    const QString base = serverBase(QStringLiteral("jellyfin"));
    const QString token = CredentialVault().loadSecret("jellyfin");
    if (base.isEmpty() || token.isEmpty()) {
        emit serverLyricsFetched(filePath, QString(), QString());
        return;
    }

    QNetworkReply *reply = trackReply(
        m_net->get(jellyfinRequest(QUrl(base + "/Audio/" + QUrl::toPercentEncoding(remoteId) + "/Lyrics"), token)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, filePath, connection = m_jellyConnectToken] {
        QString result;
        if (reply->error() == QNetworkReply::NoError && connection == m_jellyConnectToken) {
            const QJsonObject body = QJsonDocument::fromJson(reply->readAll()).object();
            // Timed lyrics are timed throughout, including a line at zero.
            const bool timed = body.value("Metadata").toObject().value("IsSynced").toBool();
            for (const QJsonValue &value : body.value("Lyrics").toArray()) {
                const QJsonObject line = value.toObject();
                const QString text = line.value("Text").toString();
                if (!text.isEmpty())
                    result += lyricLine(text, line.value("Start").toVariant().toLongLong() / 10000, timed);
            }
        }
        emit serverLyricsFetched(filePath, result.trimmed(), QStringLiteral("Jellyfin"));
    });
}

void StreamingController::fetchSubsonicLyrics(const QString &filePath, const QString &remoteId) {
    const QUrl url = signedSubsonicUrl("getLyricsBySongId.view", {{"id", remoteId}});
    if (url.isEmpty()) {
        emit serverLyricsFetched(filePath, QString(), QString());
        return;
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request));
    // Another account may reuse the song id.
    connect(reply, &QNetworkReply::finished, this, [this, reply, filePath, connection = m_subConnectToken] {
        // Servers without OpenSubsonic don't know the request.
        const QString result = reply->error() == QNetworkReply::NoError && connection == m_subConnectToken
                                   ? subsonicLyricsText(parseSubsonicBody(reply->readAll()))
                                   : QString();
        emit serverLyricsFetched(filePath, result, QStringLiteral("Your server"));
    });
}

namespace {
// How long until the next failed cover may be asked for again, or 0 when none is pausing.
qint64 nextArtRetryMs(const QHash<QString, qint64> &failedAt, qint64 now) {
    qint64 next = 0;
    for (const qint64 failed : failedAt)
        if (const qint64 wait = failed + 60000 - now; wait > 0)
            next = next ? qMin(next, wait) : wait;
    return next;
}
} // namespace

// Covers only re-ask on rebinding, so they're prompted once a pause ends. One timer serves them all, so it starts
// again for any cover that failed later and is still pausing.
void StreamingController::scheduleArtRetry(qint64 delayMs) {
    if (m_remoteArtRetryScheduled)
        return;
    m_remoteArtRetryScheduled = true;
    QTimer::singleShot(delayMs, this, [this] {
        m_remoteArtRetryScheduled = false;
        ++m_remoteArtRevision;
        emit remoteArtChanged();
        if (const qint64 next = nextArtRetryMs(m_remoteArtFailedAt, QDateTime::currentMSecsSinceEpoch()))
            scheduleArtRetry(next + 1000);
    });
}

bool StreamingController::isRemoteArtworkLoading(const QString &filePath) const {
    return m_remoteArtPending.contains(filePath);
}

QString StreamingController::remoteArtwork(const QString &filePath) {
    if (blackoutEnabled())
        return {};

    const auto cached = m_remoteArt.constFind(filePath);
    if (cached != m_remoteArt.cend()) {
        return *cached;
    }
    if (m_remoteArtPending.contains(filePath) || m_remoteArtDownloads >= kMaxArtDownloads) {
        return {};
    }
    // Retried after a pause, not on every rebind.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_remoteArtFailedAt.value(filePath, 0) < 60000)
        return {};
    const auto source = m_remoteArtSource.constFind(filePath);
    if (source == m_remoteArtSource.cend() || source->isEmpty()) {
        return {};
    }
    m_remoteArtPending.insert(filePath);
    ++m_remoteArtDownloads;
    const QString artworkSource = *source;
    QNetworkRequest request{QUrl{artworkSource}};
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    QNetworkReply *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, filePath, artworkSource] {
        releaseArtworkDownload(m_remoteArtPending, m_remoteArtDownloads, filePath);
        if (blackoutEnabled() || m_remoteArtSource.value(filePath) != artworkSource)
            return;

        if (reply->error() != QNetworkReply::NoError) {
            // Network errors are often temporary, so not cached as no artwork.
            m_remoteArtFailedAt.insert(filePath, QDateTime::currentMSecsSinceEpoch());
            scheduleArtRetry(61000);
            // The slot is free for covers waiting on it. This one keeps its pause, and the phone's queue is only
            // asked for again once a cover is really here.
            emit remoteArtChanged();
            return;
        }
        QString local;
        const QByteArray data = reply->readAll();
        const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        if (data.size() > 32 && data.size() <= kMaxArtBytes)
            local = saveCachedImage(data, filePath, contentType.contains("png", Qt::CaseInsensitive), "covers");
        m_remoteArt.insert(filePath, local);
        ++m_remoteArtRevision;
        emit remoteArtChanged();
    });
    return {};
}

QUrl StreamingController::streamSourceFor(const QString &source, const QString &remoteId, const QString &player) {
    if (const QString file = downloadedFile(source + ':' + remoteId); !file.isEmpty())
        return QUrl::fromLocalFile(file);
    const QUrl server = serverSource(source, remoteId, streamLimitKbps());
    if (server.isEmpty())
        return {};
    if (!m_relay) {
        // On the relay's thread, which only reads saved certificates.
        m_relay = std::make_unique<StreamRelay>([this](QNetworkReply *reply, const QList<QSslError> &errors) {
            handleSslErrors(reply, reply->url(), false, errors);
        });
    }
    return m_relay->addressFor(player, server);
}

QUrl StreamingController::serverSource(const QString &source, const QString &remoteId, int kbps) const {
    if (remoteId.isEmpty() || blackoutEnabled()) {
        return {};
    }
    CredentialVault vault;
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (source == "subsonic" && settings.value("stream/subsonicConnected", false).toBool()) {
        QList<QPair<QString, QString>> extra{{"id", remoteId}};
        // Over the chosen quality, the server converts to MP3.
        if (kbps > 0)
            extra.append({{"maxBitRate", QString::number(kbps)}, {"format", "mp3"}});
        return signedSubsonicUrl("stream.view", extra);
    }
    if (source == "jellyfin" && settings.value("stream/jellyfinConnected", false).toBool()) {
        const QString token = vault.loadSecret("jellyfin");
        if (token.isEmpty()) {
            return {};
        }
        // Converted only when the player can't decode it; with a chosen quality only MP3, so MP3-only speakers get it.
        QUrl url(serverBase(QStringLiteral("jellyfin")) + "/Audio/" + QUrl::toPercentEncoding(remoteId) + "/universal");
        QUrlQuery q;
        q.addQueryItem("container", kbps > 0 ? QStringLiteral("mp3")
                                             : QStringLiteral("mp3,aac,m4a,m4b,flac,alac,ogg,oga,opus,webm,webma,wav,"
                                                              "aiff,aif,wma,ape,wv,mka,mpc,dsf,dff"));
        q.addQueryItem("transcodingContainer", "mp3");
        q.addQueryItem("transcodingProtocol", "http");
        q.addQueryItem("audioCodec", "mp3");
        // High enough for lossless without a chosen quality.
        q.addQueryItem("audioBitRate", kbps > 0 ? QString::number(kbps * 1000) : QStringLiteral("320000"));
        q.addQueryItem("maxStreamingBitrate", kbps > 0 ? QString::number(kbps * 1000) : QStringLiteral("140000000"));
        q.addQueryItem("userId", settings.value("stream/jellyfinUserId").toString());
        q.addQueryItem("deviceId", settings.value("stream/deviceId").toString());
        q.addQueryItem("ApiKey", token);
        url.setQuery(q);
        return url;
    }
    return {};
}

bool StreamingController::isUnencryptedPublicUrl(const QString &serverUrl) const {
    return streaming::protocol::isUnencryptedPublicUrl(serverUrl);
}

bool StreamingController::isSavedServer(const QString &protocol, const QString &serverUrl) const {
    // Normalised like saved addresses.
    const QString typed = normalizeServerUrl(serverUrl, protocol == u"jellyfin" ? 8096 : 4533);
    const QSettings settings(m_settingsPath, QSettings::IniFormat);
    return !typed.isEmpty() &&
           typed.compare(settings.value("stream/" + protocol + "Url").toString(), Qt::CaseInsensitive) == 0;
}

bool StreamingController::isSameServer(const QString &protocol, const QString &typed, const QUrl &url) const {
    return sameServer(QUrl(normalizeServerUrl(typed, protocol == u"jellyfin" ? 8096 : 4533)), url);
}

QVariantMap StreamingController::serverConfigSnapshot() const {
    return serverConfigSnapshot(m_settingsPath);
}

QVariantMap StreamingController::serverConfigSnapshot(const QString &settingsPath) {
    QSettings settings(settingsPath, QSettings::IniFormat);
    QVariantMap snapshot;
    snapshot.insert("subsonic/url", settings.value("stream/subsonicUrl").toString());
    snapshot.insert("subsonic/username", settings.value("stream/subsonicUsername").toString());
    snapshot.insert("subsonic/connected", settings.value("stream/subsonicConnected", false).toBool());
    snapshot.insert("subsonic/trustCert", settings.value("stream/subsonicTrustCert", false).toBool());
    snapshot.insert("subsonic/awayUrl", settings.value("stream/subsonicAwayUrl").toString());
    snapshot.insert("subsonic/usesAppKey", !subsonicSecretFor(CredentialVault().loadSecret("subsonicKey"),
                                                              settings.value("stream/subsonicUrl").toString())
                                                .isEmpty());
    snapshot.insert("jellyfin/url", settings.value("stream/jellyfinUrl").toString());
    snapshot.insert("jellyfin/username", settings.value("stream/jellyfinUsername").toString());
    snapshot.insert("jellyfin/connected", settings.value("stream/jellyfinConnected", false).toBool());
    snapshot.insert("jellyfin/trustCert", settings.value("stream/jellyfinTrustCert", false).toBool());
    snapshot.insert("jellyfin/awayUrl", settings.value("stream/jellyfinAwayUrl").toString());
    snapshot.insert("quality/normal", settings.value("stream/qualityKbps", 0).toInt());
    snapshot.insert("quality/metered", settings.value("stream/meteredQualityKbps", 0).toInt());
    return snapshot;
}

namespace streaming {

namespace {

int g_failures = 0;

void check(bool condition, const char *name) {
    if (!condition) {
        ++g_failures;
        std::cerr << "streaming self-check FAILED: " << name << std::endl;
    }
}

// Snapshots must never pass on credentials.
bool holdsSecret(const QVariantMap &snapshot) {
    static const QStringList secretWords{"password", "token", "secret", "session", "credential"};
    for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it) {
        const QString key = it.key().toLower();
        const QString value = it.value().toString();
        const bool namesSecret = std::any_of(secretWords.cbegin(), secretWords.cend(),
                                             [&](const QString &word) { return key.contains(word); });
        if (namesSecret || value.contains("s3cret-pw") || value.contains("tok-abc"))
            return true;
    }
    return false;
}

} // namespace

bool runSelfChecks(bool includeVaultProbe) {
    g_failures = 0;

    check(normalizeServerUrl("music.example.com") == "https://music.example.com", "normalize-adds-https");
    check(normalizeServerUrl("  http://music.example.com/ ") == "http://music.example.com",
          "normalize-keeps-typed-http");
    check(isUnencryptedPublicUrl("http://music.example.com"), "unencrypted-public-url");
    check(!isUnencryptedPublicUrl("http://jellyfin.lan"), "unencrypted-home-url");
    const auto song = [](const QString &path, const QString &album) {
        return QVariantMap{{"filePath", path}, {"remoteAlbumId", album}};
    };
    const QVariantList refreshed = tracksAfterPartialRefresh(
        {song("subsonic:1", "loaded")},
        {song("subsonic:1", "loaded"), song("subsonic:removed", "loaded"), song("subsonic:2", "failed"),
         song("subsonic:3", "deleted"), song("subsonic:4", QString()), song("jellyfin:5", "failed"),
         song("subsonic:6", "emptied")},
        {"loaded", "emptied"}, QStringList{"loaded", "failed", "emptied"});
    check(refreshed.size() == 3 && refreshed.contains(song("subsonic:2", "failed")) &&
              refreshed.contains(song("subsonic:4", QString())),
          "partial-refresh-keeps-failed-albums-only");
    const QVariantList unreached =
        tracksAfterPartialRefresh({song("subsonic:1", "loaded")},
                                  {song("subsonic:1", "loaded"), song("subsonic:removed", "loaded"),
                                   song("subsonic:2", "unreached"), song("subsonic:6", "emptied")},
                                  {"loaded", "emptied"}, std::nullopt);
    check(unreached == QVariantList{song("subsonic:1", "loaded"), song("subsonic:2", "unreached")},
          "cut-short-album-list-keeps-unreached-albums-only");
    const QVariantList cutShort =
        tracksKeepingKnown({song("jellyfin:1", "a")},
                           {song("jellyfin:1", "a"), song("jellyfin:2", "b"), song("subsonic:3", "c")}, "jellyfin:");
    check(cutShort == QVariantList{song("jellyfin:1", "a"), song("jellyfin:2", "b")},
          "cut-short-list-keeps-known-songs");
    const QString home = "http://192.168.1.5:8096";
    check(isSavedJellyfin("a", "a", home, "") && !isSavedJellyfin("a", "b", home, home), "jellyfin-address-same-id");
    check(isSavedJellyfin("", "a", home, home) && isSavedJellyfin("", "a", "https://m.example.com", home),
          "jellyfin-address-without-saved-id");
    check(!isSavedJellyfin("", "a", home, "https://m.example.com"), "jellyfin-plain-address-not-in-use");
    const QString client = subsonicClientName();
    const QString tag = client.section(", ", -1).section('(', -1);
    check(isThisSubsonicClient(client), "own-client");
    check(isThisSubsonicClient("CassetteCat Desktop (renamed, " + tag), "own-client-renamed");
    check(!isThisSubsonicClient("CassetteCat Desktop (fedora, 000000)"), "other-client-same-name");
    check(!isUnencryptedPublicUrl("https://music.example.com"), "encrypted-public-url");
    check(isUnencryptedPublicUrl("http://100.101.1.2:8096"), "unencrypted-shared-address-url");
    check(normalizeServerUrl("https://user:password@music.example.com").isEmpty(), "normalize-rejects-userinfo");
    check(normalizeServerUrl("https://music.example.com?token=secret").isEmpty(), "normalize-rejects-query");
    check(normalizeServerUrl("https://music.example.com#fragment").isEmpty(), "normalize-rejects-fragment");
    check(normalizeServerUrl("https://music.example.com///") == "https://music.example.com", "normalize-trims-slashes");
    check(normalizeServerUrl("   ").isEmpty(), "normalize-blank");
    check(normalizeServerUrl("192.168.1.112", 8096) == "http://192.168.1.112:8096", "normalize-local-ip-default-port");
    check(normalizeServerUrl("192.168.1.112:8096", 8096) == "http://192.168.1.112:8096",
          "normalize-local-ip-explicit-port");
    check(normalizeServerUrl("http://nas.lan/music", 4533) == "http://nas.lan/music", "normalize-path-keeps-port");
    check(normalizeServerUrl("https://nas.lan", 4533) == "https://nas.lan", "normalize-https-keeps-port");
    check(normalizeServerUrl("http://localhost", 4533) == "http://localhost:4533", "normalize-localhost-default-port");
    check(normalizeServerUrl("http://nas.lan:8096", 8096) == "http://nas.lan:8096", "normalize-lan-http");

    check(md5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72", "md5-vector");
    const QString salt = randomSalt();
    check(salt.size() == 12, "salt-length");
    check(!salt.contains(QRegularExpression("[^0-9a-f]")), "salt-hex");

    const QUrl subUrl =
        subsonicUrl("https://music.example.com", "ping.view", subsonicPasswordAuth("user", "secret-password"));
    const QUrlQuery subQuery(subUrl);
    check(subQuery.queryItemValue("u") == "user", "subsonic-user");
    check(subQuery.queryItemValue("t") == md5Hex("secret-password" + subQuery.queryItemValue("s")), "subsonic-token");
    check(subQuery.queryItemValue("s").size() == 12, "subsonic-salt");
    check(subQuery.queryItemValue("v") == "1.16.1", "subsonic-version");
    check(subQuery.queryItemValue("c").startsWith("CassetteCat Desktop"), "subsonic-client");
    check(subQuery.queryItemValue("f") == "json", "subsonic-format");
    check(!subUrl.toString().contains("secret-password"), "subsonic-no-password-in-url");
    const QUrlQuery keyQuery(subsonicUrl("https://music.example.com", "ping.view", subsonicKeyAuth("k3y")));
    check(keyQuery.queryItemValue("apiKey") == "k3y", "subsonic-key");
    check(!keyQuery.hasQueryItem("u") && !keyQuery.hasQueryItem("t") && !keyQuery.hasQueryItem("p"),
          "subsonic-key-alone");
    check(subsonicSecretFor(boundSubsonicSecret("https://a.example.com", "k"), "https://a.example.com") == "k",
          "subsonic-secret-own-server");
    check(subsonicSecretFor(boundSubsonicSecret("https://a.example.com", "k"), "https://b.example.com").isEmpty(),
          "subsonic-secret-other-server");
    check(subsonicSecretFor("old-password", "https://b.example.com") == "old-password", "subsonic-secret-legacy");
    check(subsonicSecretFor("https://a.example.com\nline", "https://b.example.com") == "https://a.example.com\nline",
          "subsonic-secret-legacy-newline");
    check(subsonicUrl("https://m.example.com", "stream.view", subsonicKeyAuth("k"), {{"id", "42"}})
              .toString()
              .contains("stream.view"),
          "subsonic-stream-endpoint");

    const QJsonObject lyricsResponse = QJsonDocument::fromJson(R"({"lyricsList": {"structuredLyrics": [
        {"synced": false, "line": [{"value": "Plain"}]},
        {"synced": true, "offset": 500, "line": [{"start": 0, "value": "First"}, {"start": 61000, "value": "Second"}]}]}})")
                                           .object();
    check(subsonicLyricsText(lyricsResponse) == "[00:00.00]First\n[01:00.50]Second", "subsonic-timed-lyrics-first");
    check(subsonicLyricsText(QJsonObject{}).isEmpty(), "subsonic-no-lyrics");

    const QByteArray okBody = R"({"subsonic-response": {"status": "ok", "albumList2": {"album": [{"id": "a1"}]}}})";
    const QJsonObject okResponse = parseSubsonicBody(okBody);
    check(!okResponse.contains("_error"), "subsonic-ok");
    check(jsonArrayTolerant(okResponse.value("albumList2").toObject(), "album").size() == 1, "subsonic-album-ids");

    const QByteArray singleBody =
        R"({"subsonic-response": {"status": "ok", "album": {"id": "a1", "name": "N", "song": {"id": "s1", "title": "T"}}}})";
    const QJsonObject singleResponse = parseSubsonicBody(singleBody);
    check(jsonArrayTolerant(singleResponse.value("album").toObject(), "song").size() == 1, "subsonic-single-tolerance");

    const QByteArray failBody =
        R"({"subsonic-response": {"status": "failed", "error": {"code": 40, "message": "Wrong username"}}})";
    check(parseSubsonicBody(failBody).value("_error").toString() == "Wrong username", "subsonic-error-message");
    check(parseSubsonicBody(failBody).value("_errorCode").toInt() == 40, "subsonic-error-code");
    check(parseSubsonicBody(QByteArray("{broken")).contains("_error"), "subsonic-broken-json");

    const QString preHeader = jellyfinAuthHeader("device-1", {});
    check(preHeader.contains("Client=\"CassetteCat\""), "jellyfin-client");
    check(preHeader.contains("DeviceId=\"device-1\""), "jellyfin-device");
    check(!preHeader.contains("Token="), "jellyfin-no-token-pre-login");
    const QString postHeader = jellyfinAuthHeader("device-1", "tok123");
    check(postHeader.contains("Token=\"tok123\""), "jellyfin-token-post-login");
    check(!postHeader.contains("s3cret"), "jellyfin-no-password-in-header");

    const QByteArray itemsBody =
        R"({"Items": [{"Id": "1", "Name": "Song", "AlbumArtist": "A", "Album": "B", "AlbumId": "al", "ProductionYear": 2020, "DateCreated": "2024-01-02T03:04:05.1234567Z", "RunTimeTicks": 2100000000, "ImageTags": {"Primary": "p"}, "UserData": {"IsFavorite": true}, "Genres": ["Rock"], "Container": "mp3", "IndexNumber": 4, "ParentIndexNumber": 2}, {"Id": "2", "Name": "Bare"}]})";
    const QJsonArray items = QJsonDocument::fromJson(itemsBody).object().value("Items").toArray();
    const QVariantMap full = jellyfinTrackMap(items.at(0).toObject());
    check(full.value("filePath").toString() == "jellyfin:1", "jellyfin-path");
    check(full.value("durationSeconds").toInt() == 210, "jellyfin-duration");
    check(full.value("format").toString() == "MP3", "jellyfin-format");
    check(full.value("isFavorite").toBool(), "jellyfin-favorite");
    check(full.value("trackNumber").toInt() == 4 && full.value("discNumber").toInt() == 2, "jellyfin-track-order");
    check(full.value("year").toInt() == 2020 && full.value("dateAdded").toLongLong() == 1704164645123,
          "jellyfin-year-added");
    check(full.value("remoteArtId").toString() == "1", "jellyfin-art-item");
    const QVariantMap bare = jellyfinTrackMap(items.at(1).toObject());
    check(bare.value("artist").toString() == "Unknown Artist", "jellyfin-defaults");
    check(bare.value("remoteArtId").toString().isEmpty(), "jellyfin-no-art");

    const QVariantMap subTrack = subsonicTrackMap(
        QJsonDocument::fromJson(
            R"({"id": "s9", "title": "T", "duration": 200, "track": 4, "discNumber": 2, "year": 1999, "created": "2024-01-02T03:04:05Z"})")
            .object(),
        "Alb", "cov");
    check(subTrack.value("filePath").toString() == "subsonic:s9", "subsonic-path");
    check(subTrack.value("durationSeconds").toInt() == 200, "subsonic-duration");
    check(!subTrack.value("isFavorite").toBool(), "subsonic-unstarred");
    check(subTrack.value("trackNumber").toInt() == 4 && subTrack.value("discNumber").toInt() == 2,
          "subsonic-track-order");
    check(subTrack.value("year").toInt() == 1999 && subTrack.value("dateAdded").toLongLong() == 1704164645000,
          "subsonic-year-added");
    check(subTrack.value("remoteArtId").toString() == "cov", "subsonic-album-art-fallback");

    {
        RemoteTrackModel model("jellyfin");
        model.setTracks(
            {QVariantMap{{"source", "jellyfin"}, {"title", "J"}}, QVariantMap{{"source", "subsonic"}, {"title", "S"}}});
        check(model.rowCount() == 1, "remote-model-filter");
        check(model.data(model.index(0, 0), RemoteTrackModel::TrackRole).toMap().value("title") == "J",
              "remote-model-role");
    }

    {
        QSet<QString> pending{"jellyfin:1"};
        int downloads = 1;
        releaseArtworkDownload(pending, downloads, "jellyfin:1");
        releaseArtworkDownload(pending, downloads, "jellyfin:1");
        check(pending.isEmpty(), "remote-art-released");
        check(downloads == 0, "remote-art-slot-released");
    }

    const QString redacted = CredentialVault::redactSecrets(
        "https://m.example.com/Audio/1/stream?static=true&api_key=tok123 and t=abc&s=def Token=\"tok123\"");
    check(!redacted.contains("tok123"), "redact-token");
    check(!redacted.contains("t=abc"), "redact-subsonic-token");
    check(!CredentialVault::redactSecrets("https://m.example.com/rest/stream?apiKey=k3y&id=1").contains("k3y"),
          "redact-subsonic-key");
    const QString redactedHeaders =
        CredentialVault::redactSecrets("Authorization: Bearer secret-token\nX-Emby-Token: second-token");
    check(!redactedHeaders.contains("secret-token"), "redact-authorization-header");
    check(!redactedHeaders.contains("second-token"), "redact-emby-header");
    check(redacted.contains("static=true"), "redact-keeps-rest");

#ifdef _WIN32
    if (includeVaultProbe) {
        CredentialVault vault;
        const QString probe = QString("selfcheck\x1f\n%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
        check(vault.saveSecret("__probe__", probe), "vault-save");
        check(vault.loadSecret("__probe__") == probe, "vault-roundtrip");
        check(vault.clearSecret("__probe__"), "vault-clear");
        check(vault.loadSecret("__probe__").isEmpty(), "vault-cleared");
    }
#else
    Q_UNUSED(includeVaultProbe);
#endif

    {
        QTemporaryDir dir;
        check(dir.isValid(), "snapshot-tempdir");
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);
        settings.setValue("stream/subsonicUrl", "https://m.example.com");
        settings.setValue("stream/subsonicUsername", "user");
        settings.setValue("stream/subsonicConnected", true);
        settings.sync();
        const QVariantMap snapshot = StreamingController::serverConfigSnapshot(dir.filePath("s.ini"));
        check(snapshot.value("subsonic/url").toString() == "https://m.example.com", "snapshot-url");
        check(snapshot.value("subsonic/trustCert").toBool() == false, "snapshot-trust-cert-default-false");
        settings.setValue("stream/subsonicTrustCert", true);
        settings.sync();
        const QVariantMap snapshot2 = StreamingController::serverConfigSnapshot(dir.filePath("s.ini"));
        check(snapshot2.value("subsonic/trustCert").toBool() == true, "snapshot-trust-cert-true");
        const QString settingsPath = dir.filePath("s.ini");
        const QUrl serverUrl("https://m.example.com/rest/ping.view");
        check(!StreamingController::hasPinnedCertificate(settingsPath, serverUrl), "pinned-cert-absent");
        settings.setValue("stream/subsonicCertDigest", "ab12");
        settings.sync();
        check(StreamingController::hasPinnedCertificate(settingsPath, serverUrl), "pinned-cert-present");
        const QUrl otherUrl("https://other.example.com");
        check(!StreamingController::hasPinnedCertificate(settingsPath, otherUrl), "pinned-cert-other-host");
        settings.setValue("stream/subsonicAwayUrl", "https://other.example.com");
        settings.sync();
        check(StreamingController::hasPinnedCertificate(settingsPath, otherUrl), "pinned-cert-away-address");
        check(!holdsSecret(snapshot), "snapshot-excludes-secrets");
    }

    check(StreamingController::checkCertificateApproval(), "certificate-approval");
    check(StreamingController::checkFetchedListAge(), "list-from-before-a-like-isnt-fetched");
    check(StreamingController::checkGoneServerSongs(), "server-song-gone-only-after-a-complete-list");
    check(nextArtRetryMs({{"a", 0}, {"b", 30000}, {"c", 50000}}, 61000) == 29000 &&
              nextArtRetryMs({{"a", 0}}, 61000) == 0,
          "art-retry-waits-for-a-later-failed-cover");
    check(runDownloadSelfChecks(), "downloads");
    return g_failures == 0;
}

} // namespace streaming
