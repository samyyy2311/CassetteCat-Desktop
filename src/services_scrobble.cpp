#include "services_controller.h"

#include "app_paths.h"
#include "app_settings.h"
#include "credential_vault.h"
#include "library_controller.h"
#include "self_check.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>
#include <QTimer>
#include <QUrlQuery>

#include <memory>
#include <utility>

namespace {
constexpr auto kListenBrainzBaseUrl = "https://api.listenbrainz.org/1";
constexpr int kLovesPerPage = 1000;

struct ScrobbleNetwork {
    QLatin1StringView id;
    QLatin1StringView apiUrl;
    QLatin1StringView apiKey;
    QLatin1StringView secret;
};

constexpr ScrobbleNetwork kLibreFm{QLatin1StringView("librefm"), QLatin1StringView("https://libre.fm/2.0/"),
                                   QLatin1StringView("cassettecat"), QLatin1StringView("cassettecat_secret")};
#ifdef CASSETTECAT_LASTFM_API_KEY
constexpr ScrobbleNetwork kLastFm{QLatin1StringView("lastfm"), QLatin1StringView("https://ws.audioscrobbler.com/2.0/"),
                                  QLatin1StringView(CASSETTECAT_LASTFM_API_KEY),
                                  QLatin1StringView(CASSETTECAT_LASTFM_API_SECRET)};
#endif

const ScrobbleNetwork *scrobbleNetwork(const QString &id) {
    if (id == kLibreFm.id)
        return &kLibreFm;
#ifdef CASSETTECAT_LASTFM_API_KEY
    if (id == kLastFm.id)
        return &kLastFm;
#endif
    return nullptr;
}

QString sessionVaultKey(const QString &service) {
    return QStringLiteral("scrobble/%1_session_key").arg(service);
}

QByteArray signedRequestBody(const ScrobbleNetwork &network, QMap<QString, QString> params) {
    params.insert("api_key", network.apiKey);
    QString signature;
    for (auto it = params.cbegin(); it != params.cend(); ++it)
        signature += it.key() + it.value();
    signature += network.secret;
    params.insert("api_sig",
                  QString::fromLatin1(QCryptographicHash::hash(signature.toUtf8(), QCryptographicHash::Md5).toHex()));
    params.insert("format", "json");

    // Not QUrlQuery, which leaves "+", read as a space.
    QByteArrayList fields;
    for (auto it = params.cbegin(); it != params.cend(); ++it)
        fields.append(QUrl::toPercentEncoding(it.key()) + '=' + QUrl::toPercentEncoding(it.value()));
    return fields.join('&');
}

struct ScrobbleFields {
    QString artist;
    QString title;
    QString album;
};

// Radio and songs without artist and title aren't scrobbled. Keyed per account.
QString lovedKey(const QString &service) {
    const QString user = SettingsController::globalValue("scrobble/" + service + "_user").toString();
    return "scrobble/loved_" + service + "/" + user;
}

QString loveKey(const QString &artist, const QString &title) {
    return artist.toLower() + QChar(0x1f) + title.toLower();
}

// Unlikes an account hasn't taken yet, as artist and title spelled as sent, until it takes them.
QString keptUnlovesKey(const QString &record) {
    return QString(record).replace(QStringLiteral("scrobble/loved_"), QStringLiteral("scrobble/unloves_"));
}

QString unloveId(const QString &record, const QString &song) {
    return record + QChar(0x1e) + song;
}

ScrobbleFields scrobbleFields(const QVariantMap &track) {
    if (track.value("format").toString().toUpper() == "STREAM")
        return {};
    QString title = track.value("title").toString().trimmed();
    if (title.isEmpty())
        title = track.value("fileName").toString().trimmed();
    return {track.value("artist").toString().trimmed(), title, track.value("album").toString().trimmed()};
}

// Loves go by artist and title, so a song with no real artist is left out, as untagged namesakes share one.
ScrobbleFields loveFields(const QVariantMap &track) {
    ScrobbleFields fields = scrobbleFields(track);
    if (LibraryController::noRealArtist(fields.artist))
        fields.artist.clear();
    return fields;
}

QNetworkRequest scrobbleRequest(const ScrobbleNetwork &network) {
    QNetworkRequest request = services::detail::request(QUrl(QString(network.apiUrl)));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    return request;
}

// ListenBrainz may block requests that don't name the app.
QNetworkRequest listenBrainzRequest(const QString &path, const QString &token) {
    QNetworkRequest request = services::detail::request(QUrl(QString::fromLatin1(kListenBrainzBaseUrl) + path));
    if (!token.isEmpty())
        request.setRawHeader("Authorization", "Token " + token.toUtf8());
    return request;
}

// No answer at all, or asked to slow down.
bool listenBrainzBusy(const QNetworkReply *reply) {
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    return !status.isValid() || status.toInt() == 429;
}

QString loadScrobbleSecret(CredentialVault &vault, const QString &key, const QString &legacySetting) {
    QString secret = vault.loadSecret(key);
    const QString legacy = SettingsController::globalValue(legacySetting).toString().trimmed();
    if (legacy.isEmpty()) {
        return secret;
    }

    if (secret.isEmpty() && vault.saveSecret(key, legacy)) {
        secret = legacy;
    } else if (secret.isEmpty()) {
        qWarning() << "Legacy scrobble credential could not be migrated to secure storage.";
        return legacy;
    }
    SettingsController::setGlobalValue(legacySetting, QVariant());
    return secret;
}

// ListenBrainz's limits: 50 songs a lookup, 250 characters of title, artist and album a song, 100 songs an add.
constexpr int kPlaylistLookupSize = 50;
constexpr int kPlaylistLookupChars = 250;
constexpr int kPlaylistAddSize = 100;
constexpr auto kRecordingUri = "https://musicbrainz.org/recording/";

// Songs from \p from that can be looked up, at most a lookup's worth. A song without a title and artist, or too
// long even without its album, is left out and counts as not found; \p next is where the next lookup starts.
QJsonObject playlistLookupBody(const QVariantList &songs, int from, QList<int> &sent, int &next) {
    QJsonArray recordings;
    sent.clear();
    next = from;
    for (; next < songs.size() && recordings.size() < kPlaylistLookupSize; ++next) {
        auto [artist, title, album] = scrobbleFields(songs[next].toMap());
        if (artist.isEmpty() || title.isEmpty() || artist.size() + title.size() > kPlaylistLookupChars)
            continue;
        QJsonObject recording{{"recording_name", title}, {"artist_name", artist}};
        if (!album.isEmpty() && artist.size() + title.size() + album.size() <= kPlaylistLookupChars)
            recording.insert("release_name", album);
        recordings.append(recording);
        sent.append(next);
    }
    return {{"recordings", recordings}};
}

// A song not found comes back without a recording.
void readPlaylistLookup(const QJsonArray &answer, const QList<int> &sent, QStringList &recordings) {
    for (const QJsonValue &value : answer) {
        const QJsonObject match = value.toObject();
        const int index = match.value("index").toInt(-1);
        if (index >= 0 && index < sent.size())
            recordings[sent[index]] = match.value("recording_mbid").toString();
    }
}

// No answer, a server error or an answer without the playlist's id can each follow a playlist that was made, so trying
// again could make a second one.
bool playlistMaybeMade(int status, const QString &mbid) {
    return status == 0 || status >= 500 || (status == 200 && mbid.isEmpty());
}

QJsonObject playlistTracksBody(const QStringList &found, int from, const QString &title) {
    QJsonArray tracks;
    for (int i = from; i < qMin(found.size(), from + kPlaylistAddSize); ++i)
        tracks.append(QJsonObject{{"identifier", QJsonArray{QString::fromLatin1(kRecordingUri) + found[i]}}});
    QJsonObject playlist{{"track", tracks}};
    if (!title.isEmpty()) {
        playlist.insert("title", title);
        playlist.insert("extension",
                        QJsonObject{{"https://musicbrainz.org/doc/jspf#playlist", QJsonObject{{"public", false}}}});
    }
    return {{"playlist", playlist}};
}
} // namespace

void ServicesController::initScrobbleCredentials() {
    if (m_scrobbleCredentialsLoaded)
        return;
    CredentialVault vault;
    m_listenBrainzToken = loadScrobbleSecret(vault, QStringLiteral("scrobble/listenbrainz_token"),
                                             QStringLiteral("scrobble_secure/listenbrainz_token"));
    m_scrobbleSessionKeys.insert(
        kLibreFm.id,
        loadScrobbleSecret(vault, sessionVaultKey(kLibreFm.id), QStringLiteral("scrobble_secure/librefm_session_key")));
#ifdef CASSETTECAT_LASTFM_API_KEY
    m_scrobbleSessionKeys.insert(kLastFm.id, vault.loadSecret(sessionVaultKey(kLastFm.id)));
#endif
    m_scrobbleCredentialsLoaded = true;
}

bool ServicesController::hasListenBrainzSession() {
    initScrobbleCredentials();
    return !m_listenBrainzToken.trimmed().isEmpty();
}

bool ServicesController::hasScrobbleSession(const QString &service) {
    initScrobbleCredentials();
    return !m_scrobbleSessionKeys.value(service).trimmed().isEmpty();
}

bool ServicesController::lastFmAvailable() const {
    return scrobbleNetwork(QStringLiteral("lastfm")) != nullptr;
}

void ServicesController::saveListenBrainzSession(const QString &token, const QString &userName) {
    initScrobbleCredentials();
    const QString value = token.trimmed();
    CredentialVault vault;
    SettingsController::setGlobalValue("scrobble_secure/listenbrainz_token", QVariant());
    if (value.isEmpty() || !vault.saveSecret("scrobble/listenbrainz_token", value)) {
        qWarning() << "ListenBrainz credential could not be saved securely.";
        return;
    }
    m_listenBrainzToken = value;
    // A hold was for the previous sign-in.
    m_lovesPaused.remove(QStringLiteral("listenbrainz"));
    SettingsController::setGlobalValue("scrobble/listenbrainz_user", userName.trimmed());
    SettingsController::setGlobalValue("scrobble/listenbrainz_enabled", true);
    setListenBrainzProblem({});
}

void ServicesController::disconnectListenBrainz() {
    initScrobbleCredentials();
    dropWaitingScrobbles(QStringLiteral("listenbrainz"));
    m_listenBrainzToken.clear();
    CredentialVault vault;
    vault.clearSecret("scrobble/listenbrainz_token");
    SettingsController::setGlobalValue("scrobble_secure/listenbrainz_token", QVariant());
    // The next sign-in may be someone else.
    SettingsController::setGlobalValue(lovedKey(QStringLiteral("listenbrainz")), QVariant());
    SettingsController::setGlobalValue(keptUnlovesKey(lovedKey(QStringLiteral("listenbrainz"))), QVariant());
    SettingsController::setGlobalValue("scrobble/listenbrainz_user", QString());
    SettingsController::setGlobalValue("scrobble/listenbrainz_enabled", false);
    setListenBrainzProblem({});
}

QString ServicesController::listenBrainzProblem() const {
    return m_listenBrainzProblem;
}

void ServicesController::setListenBrainzProblem(const QString &problem) {
    if (m_listenBrainzProblem == problem)
        return;
    m_listenBrainzProblem = problem;
    emit listenBrainzProblemChanged();
}

QStringList ServicesController::scrobbleSignInNeeded() const {
    return m_scrobbleSignInNeeded;
}

void ServicesController::setScrobbleSignInNeeded(const QString &service, bool needed) {
    if (m_scrobbleSignInNeeded.contains(service) == needed)
        return;
    if (needed)
        m_scrobbleSignInNeeded.append(service);
    else
        m_scrobbleSignInNeeded.removeAll(service);
    emit scrobbleSignInNeededChanged();
}

QNetworkReply *ServicesController::submitToListenBrainz(const char *listenType, const QString &artist,
                                                        const QString &title, const QString &album, qint64 listenedAt) {
    if (!SettingsController::globalValue("scrobble/listenbrainz_enabled", false).toBool() ||
        m_listenBrainzToken.isEmpty())
        return nullptr;
    QJsonObject trackMeta{{"artist_name", artist}, {"track_name", title}};
    if (!album.isEmpty())
        trackMeta.insert("release_name", album);
    trackMeta.insert("additional_info",
                     QJsonObject{{"submission_client", "CassetteCat Desktop"},
                                 {"submission_client_version", QCoreApplication::applicationVersion()}});
    QJsonObject listen{{"track_metadata", trackMeta}};
    if (listenedAt > 0)
        listen.insert("listened_at", listenedAt);
    const QJsonObject root{{"listen_type", listenType}, {"payload", QJsonArray{listen}}};

    QNetworkRequest request = listenBrainzRequest(QStringLiteral("/submit-listens"), m_listenBrainzToken);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=utf-8");
    auto *reply = trackReply(m_net->post(request, QJsonDocument(root).toJson(QJsonDocument::Compact)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, listenType, token = m_listenBrainzToken] {
        reply->deleteLater();
        // An answer for a replaced token says nothing about the current one.
        if (token != m_listenBrainzToken)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError) {
            // Playing-now is short-lived, so only a saved listen clears the problem.
            if (qstrcmp(listenType, "single") == 0)
                setListenBrainzProblem({});
            return;
        }
        const QString reason = QJsonDocument::fromJson(reply->readAll()).object().value("error").toString();
        qWarning().noquote() << "[SCROBBLE] ListenBrainz refused" << listenType << "status=" << status << reason;
        // No answer means the network; an answer says what to fix, so its first sentence goes to Settings.
        if (status != 0)
            setListenBrainzProblem(reason.isEmpty() ? tr("ListenBrainz didn't accept your listens.")
                                                    : reason.section(QStringLiteral(". "), 0, 0) + '.');
    });
    return reply;
}

void ServicesController::saveScrobbleSession(const QString &service, const QString &username,
                                             const QString &sessionKey) {
    initScrobbleCredentials();
    const QString value = sessionKey.trimmed();
    CredentialVault vault;
    if (service == kLibreFm.id)
        SettingsController::setGlobalValue("scrobble_secure/librefm_session_key", QVariant());
    if (value.isEmpty() || !vault.saveSecret(sessionVaultKey(service), value)) {
        qWarning() << "Scrobbling credential could not be saved securely.";
        return;
    }
    m_scrobbleSessionKeys.insert(service, value);
    setScrobbleSignInNeeded(service, false);
    SettingsController::setGlobalValue("scrobble/" + service + "_user", username.trimmed());
    SettingsController::setGlobalValue("scrobble/" + service + "_enabled", true);
    m_scrobblesAgain = m_scrobblesSending;
    sendScrobbles();
}

void ServicesController::disconnectScrobbleAccount(const QString &service) {
    if (!scrobbleNetwork(service))
        return;
    initScrobbleCredentials();
    dropWaitingScrobbles(service);
    setScrobbleSignInNeeded(service, false);
    m_scrobbleSessionKeys.remove(service);
    CredentialVault vault;
    vault.clearSecret(sessionVaultKey(service));
    if (service == kLibreFm.id)
        SettingsController::setGlobalValue("scrobble_secure/librefm_session_key", QVariant());
    SettingsController::setGlobalValue(lovedKey(service), QVariant());
    SettingsController::setGlobalValue(keptUnlovesKey(lovedKey(service)), QVariant());
    SettingsController::setGlobalValue("scrobble/" + service + "_user", QString());
    SettingsController::setGlobalValue("scrobble/" + service + "_enabled", false);
}

void ServicesController::postToScrobbleAccounts(const QMap<QString, QString> &params) {
    for (const QString &service : m_scrobbleSessionKeys.keys())
        postToScrobbleAccount(service, params);
}

QNetworkReply *ServicesController::postToScrobbleAccount(const QString &service, QMap<QString, QString> params) {
    const ScrobbleNetwork *network = scrobbleNetwork(service);
    const QString sessionKey = m_scrobbleSessionKeys.value(service);
    if (!network || sessionKey.isEmpty() ||
        !SettingsController::globalValue("scrobble/" + service + "_enabled", false).toBool())
        return nullptr;
    params.insert("sk", sessionKey);
    QNetworkReply *sent = trackReply(m_net->post(scrobbleRequest(*network), signedRequestBody(*network, params)));
    connect(sent, &QNetworkReply::finished, sent, &QObject::deleteLater);
    return sent;
}

void ServicesController::validateListenBrainzToken(const QString &token) {
    const QString trimmed = token.trimmed();
    if (trimmed.isEmpty()) {
        emit listenBrainzValidationFinished(false, {}, tr("Please enter a valid user token"));
        return;
    }
    if (!onlineEnabled()) {
        emit listenBrainzValidationFinished(false, {}, tr("Offline Blackout Mode is active"));
        return;
    }

    QNetworkRequest request = listenBrainzRequest(QStringLiteral("/validate-token"), trimmed);
    QNetworkReply *reply = trackReply(m_net->get(request));
    // The transfer timeout only catches silence.
    QTimer::singleShot(services::detail::requestTimeoutMs, reply, [reply] {
        if (reply->isRunning())
            reply->abort();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, trimmed] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit listenBrainzValidationFinished(false, {}, tr("Invalid user token or network error"));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        const QJsonObject root = doc.object();
        const bool valid = root.value("valid").toBool();
        const QString userName = root.value("user_name").toString();
        if (valid && !userName.isEmpty()) {
            saveListenBrainzSession(trimmed, userName);
            CredentialVault vault;
            if (vault.loadSecret("scrobble/listenbrainz_token") == trimmed) {
                emit listenBrainzValidationFinished(true, userName, {});
            } else {
                emit listenBrainzValidationFinished(
                    false, {}, QStringLiteral("Token is valid, but secure credential storage is unavailable"));
            }
        } else {
            emit listenBrainzValidationFinished(false, {}, tr("Invalid user token or unauthorized"));
        }
    });
}

void ServicesController::authenticateScrobbleAccount(const QString &service, const QString &username,
                                                     const QString &password) {
    const QString user = username.trimmed();
    const ScrobbleNetwork *network = scrobbleNetwork(service);
    if (!network)
        return;
    if (user.isEmpty() || password.isEmpty()) {
        emit scrobbleAccountAuthFinished(service, false, {}, tr("Username and password are required"));
        return;
    }
    if (!onlineEnabled()) {
        emit scrobbleAccountAuthFinished(service, false, {}, tr("Offline Blackout Mode is active"));
        return;
    }

    QMap<QString, QString> params;
    params.insert("method", "auth.getMobileSession");
    params.insert("username", user);
    if (service == kLibreFm.id) {
        // Libre.fm takes a password token, Last.fm the password over HTTPS.
        const QByteArray passMd5 = QCryptographicHash::hash(password.toUtf8(), QCryptographicHash::Md5).toHex();
        const QByteArray token = user.toLower().toUtf8() + passMd5;
        params.insert("authToken",
                      QString::fromLatin1(QCryptographicHash::hash(token, QCryptographicHash::Md5).toHex()));
    } else {
        params.insert("password", password);
    }

    QNetworkReply *reply = trackReply(m_net->post(scrobbleRequest(*network), signedRequestBody(*network, params)));
    QTimer::singleShot(services::detail::requestTimeoutMs, reply, [reply] {
        if (reply->isRunning())
            reply->abort();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, user, service] {
        reply->deleteLater();
        const QByteArray responseData = reply->readAll();
        const QJsonObject session = QJsonDocument::fromJson(responseData).object().value("session").toObject();
        QString sessionKey = session.value("key").toString();
        const QString sessionName = session.value("name").toString(user);
        if (sessionKey.isEmpty()) {
            const QString rawText = QString::fromUtf8(responseData);
            const int keyStart = rawText.indexOf("<key>");
            if (keyStart >= 0) {
                const int keyEnd = rawText.indexOf("</key>", keyStart + 5);
                if (keyEnd > keyStart)
                    sessionKey = rawText.mid(keyStart + 5, keyEnd - keyStart - 5).trimmed();
            }
        }

        if (sessionKey.isEmpty()) {
            // Wrong passwords return an error body, which Qt reports as an HTTP error.
            const bool answered = !responseData.isEmpty();
            emit scrobbleAccountAuthFinished(service, false, {},
                                             answered ? tr("Invalid username or password")
                                                      : tr("Authentication failed. Check your network."));
            return;
        }
        saveScrobbleSession(service, sessionName, sessionKey);
        CredentialVault vault;
        if (vault.loadSecret(sessionVaultKey(service)) == sessionKey) {
            emit scrobbleAccountAuthFinished(service, true, sessionName, {});
        } else {
            emit scrobbleAccountAuthFinished(
                service, false, {}, QStringLiteral("Login succeeded, but secure credential storage is unavailable"));
        }
    });
}

void ServicesController::scrobbleNowPlaying(const QVariantMap &track) {
    if (!onlineEnabled())
        return;
    const auto [artist, title, album] = scrobbleFields(track);
    if (artist.isEmpty() || title.isEmpty())
        return;

    initScrobbleCredentials();

    submitToListenBrainz("playing_now", artist, title, album, 0);

    QMap<QString, QString> params;
    params.insert("method", "track.updateNowPlaying");
    params.insert("artist", artist);
    params.insert("track", title);
    if (!album.isEmpty())
        params.insert("album", album);
    postToScrobbleAccounts(params);
}

void ServicesController::loveTrack(const QVariantMap &track, bool loved) {
    initScrobbleCredentials();
    // A choice made during the read is newer, so the sync leaves it.
    const auto [artist, title, album] = loveFields(track);
    if (m_likesSync)
        m_likesSync->changed.insert(loveKey(artist, title));
    // Kept until the account takes it, so one made offline, held back or lost on the way goes at the next sync.
    if (!artist.isEmpty() && !title.isEmpty()) {
        for (const QString &service : likeServices(lovingServices())) {
            if (loved)
                dropKeptUnlove(lovedKey(service), loveKey(artist, title));
            else
                keepUnlove(lovedKey(service), artist, title);
        }
    }
    loveTrackOn(track, loved, {});
}

// Skips accounts that have it: by their own list when read, else the app's record.
void ServicesController::loveTrackOn(const QVariantMap &track, bool loved, const AccountLoves &onAccounts) {
    const auto [artist, title, album] = loveFields(track);
    if (artist.isEmpty() || title.isEmpty())
        return;
    // Taps and a sync's likes both say what's wanted now, even offline.
    m_wantedLoves.insert(loveKey(artist, title), loved);
    if (!onlineEnabled())
        return;
    const QString song = loveKey(artist, title);
    QStringList to;
    for (const QString &service : likeServices(lovingServices())) {
        // Not recorded, so the next sync sends it.
        if (lovesHeld(service))
            continue;
        const QString record = lovedKey(service);
        const auto known = onAccounts.constFind(record);
        const bool has = known != onAccounts.cend() ? known->contains(song) : hasLove(record, song);
        if (!loved || !has)
            to.append(record);
    }
    // Every account has it, so only an opposite choice still queued is dropped.
    if (to.isEmpty()) {
        m_loves.removeIf([&](const Love &queued) {
            return queued.artist == artist && queued.title == title && queued.loved != loved;
        });
        emit lovesChanged();
        return;
    }
    queueLove({artist, title, loved, to});
}

// One entry per song, sent once as it ended up: the same choice adds its accounts, the other choice replaces it.
void ServicesController::queueLove(const Love &love) {
    Love merged = love;
    for (const Love &queued : std::as_const(m_loves)) {
        if (queued.artist != love.artist || queued.title != love.title || queued.loved != love.loved)
            continue;
        for (const QString &record : queued.to)
            if (!merged.to.contains(record))
                merged.to.append(record);
    }
    m_loves.removeIf([&](const Love &queued) { return queued.artist == love.artist && queued.title == love.title; });
    m_loves.append(merged);
    emit lovesChanged();
    if (!m_lovesRunning)
        sendNextLove();
}

void ServicesController::sendNextLove() {
    if (m_loves.isEmpty() || !onlineEnabled()) {
        m_lovesRunning = false;
        if (!m_loves.isEmpty()) {
            m_loves.clear();
            emit lovesChanged();
        }
        return;
    }
    m_lovesRunning = true;
    const Love love = m_loves.takeFirst();
    sendLove(love);
    emit lovesChanged();
    // A ListenBrainz love takes two requests, and it asks for one a second.
    const bool toListenBrainz = love.to.contains(lovedKey(QStringLiteral("listenbrainz")));
    QTimer::singleShot(toListenBrainz ? 2000 : 1000, this, &ServicesController::sendNextLove);
}

void ServicesController::sendLove(const Love &love) {
    initScrobbleCredentials();
    sendLoveToScrobblers(love);
    if (!love.to.contains(lovedKey(QStringLiteral("listenbrainz"))) || lovesHeld(QStringLiteral("listenbrainz")) ||
        !SettingsController::globalValue("scrobble/listenbrainz_enabled", false).toBool() ||
        m_listenBrainzToken.isEmpty())
        return;
    sendLoveToListenBrainz(love);
}

void ServicesController::sendLoveToScrobblers(const Love &love) {
    const QString key = loveKey(love.artist, love.title);
    for (auto it = m_scrobbleSessionKeys.cbegin(); it != m_scrobbleSessionKeys.cend(); ++it) {
        const ScrobbleNetwork *network = scrobbleNetwork(it.key());
        const QString record = lovedKey(it.key());
        if (!network || it.value().isEmpty() || !love.to.contains(record) || lovesHeld(it.key()) ||
            !SettingsController::globalValue("scrobble/" + it.key() + "_enabled", false).toBool())
            continue;
        if (!startLove(record, love))
            continue;
        const QMap<QString, QString> params{{"method", love.loved ? "track.love" : "track.unlove"},
                                            {"artist", love.artist},
                                            {"track", love.title},
                                            {"sk", it.value()}};
        QNetworkReply *sent = trackReply(m_net->post(scrobbleRequest(*network), signedRequestBody(*network, params)));
        // The account it was sent from, even if someone signs in before the answer.
        connect(sent, &QNetworkReply::finished, this, [this, sent, record, key, loved = love.loved] {
            sent->deleteLater();
            // Only what the account took is recorded, so failures resend next sync.
            const QByteArray answer = sent->readAll();
            const bool taken = sent->error() == QNetworkReply::NoError && !answer.contains("\"error\"");
            if (!taken)
                qWarning().noquote() << "[SCROBBLE]" << record << "didn't take a" << (loved ? "love" : "unlove")
                                     << sent->errorString() << answer.left(200);
            finishLove(record, key, taken);
        });
    }
}

// Feedback needs a MusicBrainz recording, which the files don't name.
void ServicesController::sendLoveToListenBrainz(const Love &love) {
    const QString record = lovedKey(QStringLiteral("listenbrainz"));
    const QString key = loveKey(love.artist, love.title);
    if (!startLove(record, love))
        return;
    QNetworkRequest lookup = listenBrainzRequest(QStringLiteral("/metadata/lookup/"), m_listenBrainzToken);
    QUrl lookupUrl = lookup.url();
    lookupUrl.setQuery(QUrlQuery{{"artist_name", love.artist}, {"recording_name", love.title}});
    lookup.setUrl(lookupUrl);
    // Every way out ends the request in flight, or the song would never be sent again.
    QTimer::singleShot(
        listenBrainzDelay(), this, [this, lookup, loved = love.loved, key, record, token = m_listenBrainzToken] {
            if (!listenBrainzOpen(token))
                return finishLove(record, key, false);
            auto *reply = trackReply(m_net->get(lookup));
            connect(reply, &QNetworkReply::finished, this, [this, reply, loved, key, record, token] {
                reply->deleteLater();
                if (listenBrainzBusy(reply)) {
                    // An answer to a sign-in since replaced says nothing about this one.
                    if (token == m_listenBrainzToken)
                        holdLoves(QStringLiteral("listenbrainz"));
                    return finishLove(record, key, false);
                }
                const QString mbid =
                    QJsonDocument::fromJson(reply->readAll()).object().value("recording_mbid").toString();
                if (reply->error() != QNetworkReply::NoError) {
                    qWarning().noquote() << "[SCROBBLE] ListenBrainz lookup for a love failed" << reply->errorString();
                } else if (mbid.isEmpty()) {
                    qInfo() << "[SCROBBLE] ListenBrainz has no recording for a loved song, so it isn't sent";
                    // Nothing there to unlove if the app never loved it there. One it did love, under a recording
                    // the lookup no longer finds, stays kept, and is tried at the next few syncs this launch.
                    if (!loved && !lovedSongs(record).contains(key) && !m_wantedLoves.value(key, false))
                        dropKeptUnlove(record, key);
                    else if (!loved)
                        ++m_unloveMisses[unloveId(record, key)];
                }
                // Signed out, replaced, disabled or taken offline during the lookup too.
                if (reply->error() != QNetworkReply::NoError || mbid.isEmpty() || !listenBrainzOpen(token))
                    return finishLove(record, key, false);
                QTimer::singleShot(listenBrainzDelay(), this, [this, mbid, loved, key, record, token] {
                    if (!listenBrainzOpen(token))
                        return finishLove(record, key, false);
                    sendListenBrainzFeedback(mbid, loved, key, record, token);
                });
            });
        });
}

void ServicesController::sendListenBrainzFeedback(const QString &mbid, bool loved, const QString &key,
                                                  const QString &record, const QString &token) {
    QNetworkRequest feedback = listenBrainzRequest(QStringLiteral("/feedback/recording-feedback"), token);
    feedback.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=utf-8");
    const QJsonObject body{{"recording_mbid", mbid}, {"score", loved ? 1 : 0}};
    QNetworkReply *sent = trackReply(m_net->post(feedback, QJsonDocument(body).toJson(QJsonDocument::Compact)));
    connect(sent, &QNetworkReply::finished, this, [this, sent, key, loved, record, token] {
        sent->deleteLater();
        const bool taken = sent->error() == QNetworkReply::NoError;
        if (!taken && listenBrainzBusy(sent)) {
            if (token == m_listenBrainzToken)
                holdLoves(QStringLiteral("listenbrainz"));
        } else if (!taken) {
            qWarning().noquote() << "[SCROBBLE] ListenBrainz didn't take a" << (loved ? "love" : "unlove")
                                 << sent->errorString();
        }
        finishLove(record, key, taken);
    });
}

// Each account's list first, so loves from elsewhere aren't resent.
void ServicesController::syncLikes(const QVariantList &likedTracks, const QVariantList &libraryTracks, bool allFound) {
    initScrobbleCredentials();
    m_lovesPaused.clear();
    m_likesSync = LikesSync{likedTracks, libraryTracks};
    m_likesSync->allFound = allFound;
    const quint64 sync = ++m_likesSyncId;
    const QStringList services = onlineEnabled() ? likeServices(lovingServices()) : QStringList();
    m_likesSync->waiting = int(services.size());
    for (const QString &service : services)
        readAccountLoves(service, sync, 0);
    if (services.isEmpty())
        finishLikesSync();
}

void ServicesController::readAccountLoves(const QString &service, quint64 sync, int position, bool waited) {
    const QString user = SettingsController::globalValue("scrobble/" + service + "_user").toString();
    const bool listenBrainz = service == u"listenbrainz";
    if (listenBrainz && !waited) {
        QTimer::singleShot(listenBrainzDelay(), this,
                           [this, service, sync, position, record = lovedKey(service), token = m_listenBrainzToken] {
                               if (listenBrainzOpen(token) && record == lovedKey(service))
                                   return readAccountLoves(service, sync, position, true);
                               // Falls back to the app's record, as a failed read does.
                               if (sync != m_likesSyncId || !m_likesSync)
                                   return;
                               m_likesSync->onAccounts.remove(record);
                               if (--m_likesSync->waiting == 0)
                                   finishLikesSync();
                           });
        return;
    }
    QUrl url;
    if (listenBrainz) {
        url = QUrl(QString::fromLatin1(kListenBrainzBaseUrl) + "/feedback/user/" +
                   QString::fromLatin1(QUrl::toPercentEncoding(user)) + "/get-feedback");
        url.setQuery(QUrlQuery{{"score", "1"},
                               {"count", QString::number(kLovesPerPage)},
                               {"offset", QString::number(position)},
                               {"metadata", "true"}});
    } else {
        const ScrobbleNetwork *network = scrobbleNetwork(service);
        url = QUrl(QString(network->apiUrl));
        url.setQuery(QUrlQuery{{"method", "user.getLovedTracks"},
                               {"user", user},
                               {"api_key", QString(network->apiKey)},
                               {"limit", QString::number(kLovesPerPage)},
                               {"page", QString::number(position + 1)},
                               {"format", "json"}});
    }
    QNetworkRequest request = services::detail::request(url);
    QNetworkReply *reply = trackReply(m_net->get(request));
    // Keyed by account record, so a list read before another sign-in isn't used for it.
    connect(
        reply, &QNetworkReply::finished, this,
        [this, reply, service, sync, position, listenBrainz, record = lovedKey(service), token = m_listenBrainzToken] {
            reply->deleteLater();
            if (sync != m_likesSyncId || !m_likesSync)
                return;
            const QJsonObject body = QJsonDocument::fromJson(reply->readAll()).object();
            if (listenBrainz && listenBrainzBusy(reply) && token == m_listenBrainzToken)
                holdLoves(service);
            const std::optional<LovedPage> page =
                reply->error() != QNetworkReply::NoError || record != lovedKey(service) ? std::nullopt
                : listenBrainz                                                          ? feedbackPage(body)
                                                                                        : lovedTracksPage(body);
            // Falls back to the app's record.
            if (!page) {
                m_likesSync->onAccounts.remove(record);
            } else {
                m_likesSync->onAccounts[record].unite(page->songs);
                const int next = position + (listenBrainz ? kLovesPerPage : 1);
                if (next < page->total) {
                    readAccountLoves(service, sync, next);
                    return;
                }
            }
            if (--m_likesSync->waiting == 0)
                finishLikesSync();
        });
}

std::optional<ServicesController::LovedPage> ServicesController::lovedTracksPage(const QJsonObject &reply) {
    const QJsonValue loved = reply.value("lovedtracks");
    if (!loved.isObject())
        return std::nullopt;
    // A single song comes as an object, not a list.
    const QJsonValue track = loved["track"];
    const QJsonArray tracks = track.isArray() ? track.toArray() : QJsonArray{track};
    LovedPage page;
    for (const QJsonValue &value : tracks) {
        const QString title = value["name"].toString();
        const QString artist = value["artist"]["name"].toString();
        if (!title.isEmpty() && !artist.isEmpty())
            page.songs.insert(loveKey(artist, title));
    }
    page.total = loved["@attr"]["totalPages"].toString().toInt();
    return page;
}

std::optional<ServicesController::LovedPage> ServicesController::feedbackPage(const QJsonObject &reply) {
    if (!reply.value("feedback").isArray())
        return std::nullopt;
    LovedPage page;
    for (const QJsonValue &value : reply.value("feedback").toArray()) {
        // Recordings without details can't be matched.
        const QString title = value["track_metadata"]["track_name"].toString();
        const QString artist = value["track_metadata"]["artist_name"].toString();
        if (!title.isEmpty() && !artist.isEmpty())
            page.songs.insert(loveKey(artist, title));
    }
    page.total = reply.value("total_count").toInt();
    return page;
}

void ServicesController::finishLikesSync() {
    const LikesSync sync = *std::exchange(m_likesSync, std::nullopt);
    QSet<QString> liked;
    for (const QVariant &value : sync.liked) {
        const QVariantMap track = value.toMap();
        const auto [artist, title, album] = loveFields(track);
        liked.insert(loveKey(artist, title));
        if (!sync.changed.contains(loveKey(artist, title)))
            loveTrackOn(track, true, sync.onAccounts);
    }
    // A liked song not yet matched might be one an unlove would take back, so only loves go until it's found.
    if (!sync.allFound)
        return;
    // Only from accounts the app sent it to, so website loves stay.
    QStringList records;
    for (const QString &service : likeServices(lovingServices()))
        records.append(lovedKey(service));
    // Merged per song, as queueing a song replaces what's queued for it.
    QHash<QString, Love> unloves;
    for (const QString &record : std::as_const(records)) {
        for (const QString &kept : SettingsController::globalValue(keptUnlovesKey(record)).toStringList()) {
            const QString artist = kept.section(QChar(0x1f), 0, 0);
            const QString title = kept.section(QChar(0x1f), 1);
            const QString key = loveKey(artist, title);
            if (LibraryController::noRealArtist(artist) || liked.contains(key) || sync.changed.contains(key) ||
                m_lovesInFlight.contains(unloveId(record, key)) || unloveGivenUp(record, key))
                continue;
            Love &love = unloves[key];
            love = {artist, title, false, love.to + QStringList{record}};
        }
    }
    QHash<QString, QSet<QString>> loved;
    for (const QString &record : std::as_const(records)) {
        const QStringList songs = lovedSongs(record);
        loved.insert(record, QSet<QString>(songs.cbegin(), songs.cend()));
    }
    for (const QVariant &value : sync.library) {
        const auto [artist, title, album] = loveFields(value.toMap());
        const QString key = loveKey(artist, title);
        if (artist.isEmpty() || title.isEmpty() || liked.contains(key) || sync.changed.contains(key))
            continue;
        for (const QString &record : records) {
            if (loved.value(record).contains(key) && !m_lovesInFlight.contains(unloveId(record, key)) &&
                !unloveGivenUp(record, key)) {
                Love &love = unloves[key];
                if (love.to.isEmpty())
                    love = {artist, title, false, {}};
                if (!love.to.contains(record))
                    love.to.append(record);
            }
        }
    }
    for (const Love &love : std::as_const(unloves)) {
        m_wantedLoves.insert(loveKey(love.artist, love.title), false);
        queueLove(love);
    }
}

void ServicesController::keepUnlove(const QString &record, const QString &artist, const QString &title) {
    QStringList kept = SettingsController::globalValue(keptUnlovesKey(record)).toStringList();
    const QString song = artist + QChar(0x1f) + title;
    if (!kept.contains(song))
        SettingsController::setGlobalValue(keptUnlovesKey(record), kept << song);
}

void ServicesController::dropKeptUnlove(const QString &record, const QString &song) {
    QStringList kept = SettingsController::globalValue(keptUnlovesKey(record)).toStringList();
    if (kept.removeIf([&](const QString &entry) {
            return loveKey(entry.section(QChar(0x1f), 0, 0), entry.section(QChar(0x1f), 1)) == song;
        }))
        SettingsController::setGlobalValue(keptUnlovesKey(record), kept);
}

// Checked again when a delayed request is due: it may have been turned off, taken offline or signed out meanwhile.
bool ServicesController::listenBrainzOpen(const QString &token) const {
    return !lovesHeld(QStringLiteral("listenbrainz")) && onlineEnabled() && token == m_listenBrainzToken &&
           SettingsController::globalValue("scrobble/listenbrainz_enabled", false).toBool();
}

bool ServicesController::lovesHeld(const QString &service) const {
    return m_lovesPaused.value(service) > QDateTime::currentMSecsSinceEpoch();
}

// Waiting loves leave that service out, unrecorded, so the next sync sends them; other services carry on.
void ServicesController::holdLoves(const QString &service) {
    if (lovesHeld(service))
        return;
    constexpr int holdMs = 15 * 60 * 1000;
    const qint64 until = QDateTime::currentMSecsSinceEpoch() + holdMs;
    m_lovesPaused.insert(service, until);
    QTimer::singleShot(holdMs, this, [this, service, until] { endLovesHold(service, until); });
    qWarning().noquote() << "[SCROBBLE]" << service
                         << "isn't answering, so loves to it wait 15 minutes or for the next sync";
    const QString prefix = "scrobble/loved_" + service + "/";
    for (Love &love : m_loves)
        love.to.removeIf([&](const QString &record) { return record.startsWith(prefix); });
    m_loves.removeIf([](const Love &love) { return love.to.isEmpty(); });
    emit lovesChanged();
}

// Likes made during the hold go out then, not at the next launch. Not if a sync or a sign-in lifted the hold first, or
// the account was signed out or taken offline meanwhile; one that fails again starts a new hold.
void ServicesController::endLovesHold(const QString &service, qint64 until) {
    if (m_lovesPaused.value(service) != until || !onlineEnabled() || !lovingServices().contains(service))
        return;
    m_lovesPaused.remove(service);
    emit lovesHoldEnded();
}

// ListenBrainz asks for at most one request a second; this books the next free second.
int ServicesController::listenBrainzDelay() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 at = qMax(now, m_nextListenBrainzAt);
    m_nextListenBrainzAt = at + 1000;
    return int(at - now);
}

bool ServicesController::checkPlaylistSaves() {
    SelfCheck check("Playlist saves");
    ServicesController services;
    // Saving a playlist: 120 songs, the second without an artist, the third and fourth near the character limit.
    QVariantList songs;
    for (int i = 0; i < 120; ++i)
        songs.append(QVariantMap{{"title", QString("Song %1").arg(i)}, {"artist", "Bo"}, {"album", "Far"}});
    songs[1] = QVariantMap{{"title", "No artist"}};
    songs[2] = QVariantMap{{"title", QString(240, 'a')}, {"artist", "Bo"}, {"album", "Far Away"}};
    songs[3] = QVariantMap{{"title", QString(240, 'a')}, {"artist", "Bo"}, {"album", QString(20, 'b')}};
    QList<int> sent;
    int next = 0;
    QJsonArray lookup = playlistLookupBody(songs, 0, sent, next).value("recordings").toArray();
    check.expect(lookup.size() == 50 && sent.first() == 0 && sent[1] == 2 && next == 51 &&
                     lookup[0].toObject().value("recording_name") == "Song 0" &&
                     lookup[0].toObject().value("release_name") == "Far",
                 "looks up a playlist 50 songs at a time, in order, skipping songs without an artist");
    check.expect(lookup[1].toObject().value("release_name") == "Far Away" &&
                     !lookup[2].toObject().contains("release_name"),
                 "drops the album from a lookup that would pass 250 characters");
    QStringList recordings(songs.size(), QString());
    readPlaylistLookup(QJsonArray{QJsonObject{{"index", 0}, {"recording_mbid", "r0"}},
                                  QJsonObject{{"index", 1}, {"artist_name_arg", "Bo"}},
                                  QJsonObject{{"index", 2}, {"recording_mbid", "r3"}}},
                       sent, recordings);
    check.expect(recordings[0] == "r0" && recordings[2].isEmpty() && recordings[3] == "r3",
                 "matches lookups by index and leaves a song not found out");
    const QStringList found(150, QStringLiteral("id"));
    const QJsonObject create = playlistTracksBody(found, 0, "Mix").value("playlist").toObject();
    const QJsonObject add = playlistTracksBody(found, 100, {}).value("playlist").toObject();
    check.expect(create.value("track").toArray().size() == 100 && add.value("track").toArray().size() == 50 &&
                     create.value("track").toArray()[0].toObject().value("identifier") ==
                         QJsonArray{"https://musicbrainz.org/recording/id"} &&
                     create.value("title") == "Mix" && !add.contains("title") &&
                     create.value("extension")
                             .toObject()
                             .value("https://musicbrainz.org/doc/jspf#playlist")
                             .toObject()
                             .value("public") == false,
                 "makes the playlist private and adds songs 100 at a time");
    check.expect(playlistMaybeMade(0, {}) && playlistMaybeMade(502, {}) && playlistMaybeMade(200, {}) &&
                     !playlistMaybeMade(200, "m") && !playlistMaybeMade(400, {}),
                 "asks to check ListenBrainz first when a playlist may have been made");

    // Signed out meanwhile, so nothing is sent.
    services.initScrobbleCredentials();
    services.m_listenBrainzToken.clear();
    QStringList said;
    connect(&services, &ServicesController::listenBrainzPlaylistSaved, &services,
            [&said](const QString &message) { said.append(message); });
    services.m_playlistSaves.append({"mix", "Mix", songs, QStringList(songs.size(), "id"), 120, "made", 100, 0, "t"});
    services.runPlaylistSave();
    check.expect(said.size() == 1 && said[0].contains("at least 100 of 120 song") && services.m_playlistSaves.isEmpty(),
                 "says how far a playlist got when saving stops partway");
    services.m_playlistSaves.append({"mix", "Mix", songs, QStringList(songs.size(), "id"), 120, "made", 120, 0, "t"});
    services.runPlaylistSave();
    check.expect(said.size() == 2 && said[1].contains("Saved 120 of 120 song") && services.m_playlistSaves.isEmpty(),
                 "says a playlist with every song in it is saved, even if signed out since");
    services.saveToListenBrainz("mix", "Mix", songs);
    check.expect(said.size() == 3 && said[2] == "ListenBrainz was turned off or disconnected, so nothing was saved." &&
                     services.listenBrainzSaving().isEmpty(),
                 "saves nothing to ListenBrainz without a sign-in");
    return check.passed();
}

bool ServicesController::checkLoves() {
    SelfCheck check("Loves");
    const QNetworkRequest request = listenBrainzRequest(QStringLiteral("/metadata/lookup/"), QStringLiteral("t"));
    check.expect(request.header(QNetworkRequest::UserAgentHeader).toString().startsWith("CassetteCat/"),
                 "names the app to ListenBrainz");
    check.expect(request.rawHeader("Authorization") == "Token t", "signs ListenBrainz requests");
    check.expect(
        scrobbleRequest(kLibreFm).header(QNetworkRequest::UserAgentHeader).toString().startsWith("CassetteCat/"),
        "names the app to scrobbling services");

    ServicesController services;
    const QString listenBrainz = "scrobble/loved_listenbrainz/me";
    const QString libreFm = "scrobble/loved_librefm/me";
    services.m_loves = {{"A", "One", true, {listenBrainz, libreFm}}, {"B", "Two", true, {listenBrainz}}};
    services.holdLoves(QStringLiteral("listenbrainz"));
    check.expect(services.m_loves.size() == 1 && services.m_loves[0].to == QStringList{libreFm},
                 "holds loves to ListenBrainz when it stops answering, and keeps the others");
    check.expect(!services.lovesHeld(QStringLiteral("librefm")), "holds only the service that stopped answering");
    check.expect(likeServices({"lastfm", "librefm", "listenbrainz"}) == QStringList{"librefm", "listenbrainz"},
                 "never sends likes to Last.fm");
    // Check output goes to a test profile, so ListenBrainz can be turned on here.
    services.m_lovesPaused.clear();
    services.m_listenBrainzToken = QStringLiteral("now");
    SettingsController::setGlobalValue("scrobble/listenbrainz_enabled", true);
    check.expect(services.listenBrainzOpen(QStringLiteral("now")), "sends a delayed request for the same sign-in");
    check.expect(!services.listenBrainzOpen(QStringLiteral("before")),
                 "drops a delayed request for a replaced sign-in");
    bool syncAsked = false;
    connect(&services, &ServicesController::lovesHoldEnded, [&] { syncAsked = true; });
    services.holdLoves(QStringLiteral("listenbrainz"));
    const qint64 until = services.m_lovesPaused.value(QStringLiteral("listenbrainz"));
    services.endLovesHold(QStringLiteral("listenbrainz"), until - 1);
    const bool leavesNewerHold = !syncAsked && services.lovesHeld(QStringLiteral("listenbrainz"));
    services.endLovesHold(QStringLiteral("listenbrainz"), until);
    check.expect(leavesNewerHold && syncAsked && !services.lovesHeld(QStringLiteral("listenbrainz")),
                 "syncs likes once when its own ListenBrainz hold ends, and leaves a newer hold alone");
    SettingsController::setGlobalValue("scrobble/listenbrainz_enabled", false);

    // ListenBrainz is off in the check's settings, so the delayed read is skipped and the sync still finishes.
    ServicesController skipped;
    skipped.m_likesSync = LikesSync{};
    skipped.m_likesSync->waiting = 1;
    skipped.readAccountLoves(QStringLiteral("listenbrainz"), skipped.m_likesSyncId, 0);
    QElapsedTimer waited;
    waited.start();
    while (skipped.m_likesSync && waited.elapsed() < 3000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    check.expect(!skipped.m_likesSync, "finishes a likes sync when a delayed account read is skipped");

    const int first = services.listenBrainzDelay();
    const int second = services.listenBrainzDelay();
    check.expect(first == 0 && second >= 990 && second <= 1000, "spaces ListenBrainz requests a second apart");
    return check.passed();
}

bool ServicesController::checkKeptLoves() {
    SelfCheck check("Kept loves");
    const QString listenBrainz = "scrobble/loved_listenbrainz/me";
    const QString libreFm = "scrobble/loved_librefm/me";
    // Signed in to Libre.fm in the check's profile, with sending stopped so nothing leaves the computer.
    ServicesController kept;
    kept.m_scrobbleSessionKeys.insert(QStringLiteral("librefm"), QStringLiteral("k"));
    SettingsController::setGlobalValue("scrobble/librefm_user", "me");
    SettingsController::setGlobalValue("scrobble/listenbrainz_user", "me");
    SettingsController::setGlobalValue("scrobble/librefm_enabled", true);
    kept.m_lovesRunning = true;
    kept.keepUnlove(libreFm, "Bo", "Far Away");
    kept.keepUnlove(libreFm, "Bo", "Far Away");
    kept.m_likesSync = LikesSync{};
    kept.finishLikesSync();
    check.expect(kept.m_loves.size() == 1 && kept.m_loves[0].artist == "Bo" && kept.m_loves[0].title == "Far Away" &&
                     !kept.m_loves[0].loved && kept.m_loves[0].to == QStringList{libreFm},
                 "sends a held-back unlove at the next sync, spelled as it was");
    kept.m_loves.clear();
    kept.m_likesSync = LikesSync{};
    kept.m_likesSync->allFound = false;
    kept.finishLikesSync();
    check.expect(kept.m_loves.isEmpty(), "holds a kept unlove while a liked server song isn't matched yet");
    const QString song = loveKey("Bo", "Far Away");
    const Love like{"Bo", "Far Away", true, {libreFm}};
    const Love unlike{"Bo", "Far Away", false, {libreFm}};
    const bool onlyOne = kept.startLove(libreFm, like) && !kept.startLove(libreFm, unlike);
    kept.m_wantedLoves.insert(song, false);
    kept.finishLove(libreFm, song, true);
    check.expect(onlyOne && kept.lovedSongs(libreFm).contains(song) && kept.m_loves.size() == 1 &&
                     !kept.m_loves[0].loved && kept.m_loves[0].to == QStringList{libreFm} &&
                     !SettingsController::globalValue(keptUnlovesKey(libreFm)).toStringList().isEmpty(),
                 "sends one request per account and song, then the newer choice once the first is taken");
    kept.m_loves.clear();
    kept.startLove(libreFm, unlike);
    const bool hiddenWhileUnloving = !kept.hasLove(libreFm, song);
    kept.finishLove(libreFm, song, true);
    check.expect(hiddenWhileUnloving && !kept.lovedSongs(libreFm).contains(song) && kept.m_loves.isEmpty() &&
                     SettingsController::globalValue(keptUnlovesKey(libreFm)).toStringList().isEmpty(),
                 "forgets a kept unlove once the account takes it and it's still wanted");
    kept.keepUnlove(libreFm, "Bo", "Far Away");
    kept.startLove(libreFm, like);
    kept.finishLove(libreFm, song, false);
    check.expect(kept.m_loves.isEmpty() && kept.m_lovesInFlight.isEmpty() &&
                     !SettingsController::globalValue(keptUnlovesKey(libreFm)).toStringList().isEmpty(),
                 "sends nothing more after a request that wasn't taken, and keeps the unlove for the next sync");
    const QString someoneElse = QStringLiteral("scrobble/loved_librefm/someone");
    kept.startLove(someoneElse, like);
    kept.finishLove(someoneElse, song, true);
    check.expect(kept.lovedSongs(someoneElse).isEmpty() && kept.m_loves.isEmpty(),
                 "records and resends nothing for an account signed out since");
    kept.m_loves = {like};
    kept.queueLove({"Bo", "Far Away", true, {listenBrainz}});
    const bool merges = kept.m_loves.size() == 1 && kept.m_loves[0].to == QStringList({listenBrainz, libreFm});
    kept.queueLove(unlike);
    check.expect(merges && kept.m_loves.size() == 1 && !kept.m_loves[0].loved,
                 "adds accounts to a queued choice, and lets the other choice replace it");
    kept.m_loves.clear();
    kept.m_unloveMisses.insert(unloveId(libreFm, song), 3);
    kept.recordLove(libreFm, song, true);
    kept.m_likesSync = LikesSync{};
    kept.m_likesSync->library = {QVariantMap{{"artist", "Bo"}, {"title", "Far Away"}}};
    kept.finishLikesSync();
    check.expect(kept.m_loves.isEmpty() &&
                     !SettingsController::globalValue(keptUnlovesKey(libreFm)).toStringList().isEmpty(),
                 "keeps an unlove ListenBrainz can't match, but stops sending it after three misses this launch");
    kept.recordLove(libreFm, song, false);
    kept.dropKeptUnlove(libreFm, song);
    // Likes restored from a backup reach the accounts through a sync, not a tap.
    const QVariantMap track{{"artist", "Bo"}, {"title", "Far Away"}};
    kept.m_wantedLoves.insert(song, false);
    kept.m_likesSync = LikesSync{};
    kept.m_likesSync->liked = {track};
    kept.finishLikesSync();
    const bool sendsLike = kept.m_loves.size() == 1 && kept.m_loves[0].loved;
    kept.m_loves.clear();
    kept.startLove(libreFm, like);
    kept.finishLove(libreFm, song, true);
    check.expect(sendsLike && kept.m_loves.isEmpty(),
                 "takes a sync's like as the wanted choice, so no unlove follows it");
    kept.m_unloveMisses.clear();
    kept.m_likesSync = LikesSync{};
    kept.m_likesSync->library = {track};
    kept.finishLikesSync();
    const bool sendsUnlike = kept.m_loves.size() == 1 && !kept.m_loves[0].loved;
    kept.m_loves.clear();
    kept.startLove(libreFm, unlike);
    kept.finishLove(libreFm, song, true);
    check.expect(sendsUnlike && kept.m_loves.isEmpty() && !kept.lovedSongs(libreFm).contains(song),
                 "takes a sync's unlove as the wanted choice, so no like follows it");
    SettingsController::setGlobalValue("scrobble/librefm_enabled", false);
    SettingsController::setGlobalValue("scrobble/librefm_user", QString());
    SettingsController::setGlobalValue("scrobble/listenbrainz_user", QString());
    return check.passed();
}

bool ServicesController::checkUntaggedLoves() {
    SelfCheck check("Untagged loves");
    const QString libreFm = "scrobble/loved_librefm/me";
    // Signed in to Libre.fm in the check's profile, with sending stopped so nothing leaves the computer.
    ServicesController services;
    services.m_scrobbleCredentialsLoaded = true;
    services.m_scrobbleSessionKeys.insert(QStringLiteral("librefm"), QStringLiteral("k"));
    SettingsController::setGlobalValue("scrobble/librefm_user", "me");
    SettingsController::setGlobalValue("scrobble/librefm_enabled", true);
    services.m_lovesRunning = true;
    SettingsController::setGlobalValue(keptUnlovesKey(libreFm), QVariant());
    const QVariantMap untagged{{"title", "Intro"}, {"artist", "Unknown Artist"}, {"filePath", "C:/a/Intro.mp3"}};
    const QVariantMap namesake{{"title", "Intro"}, {"artist", "unknown artist"}, {"filePath", "C:/b/Intro.mp3"}};
    services.loveTrack(untagged, false);
    services.m_likesSync = LikesSync{};
    services.m_likesSync->liked = {namesake};
    services.m_likesSync->library = {untagged, namesake};
    services.finishLikesSync();
    const bool leavesUntagged =
        services.m_loves.isEmpty() && SettingsController::globalValue(keptUnlovesKey(libreFm)).toStringList().isEmpty();
    services.loveTrack(QVariantMap{{"title", "Far"}, {"artist", "Bo"}}, false);
    check.expect(leavesUntagged && !SettingsController::globalValue(keptUnlovesKey(libreFm)).toStringList().isEmpty(),
                 "leaves untagged namesakes out of loves, so unliking one queues no unlove");
    SettingsController::setGlobalValue(keptUnlovesKey(libreFm), QVariant());
    SettingsController::setGlobalValue("scrobble/librefm_enabled", false);
    SettingsController::setGlobalValue("scrobble/librefm_user", QString());
    return check.passed();
}

bool ServicesController::unloveGivenUp(const QString &record, const QString &song) const {
    constexpr int kTries = 3;
    return m_unloveMisses.value(unloveId(record, song)) >= kTries;
}

bool ServicesController::startLove(const QString &record, const Love &love) {
    const QString id = unloveId(record, loveKey(love.artist, love.title));
    if (m_lovesInFlight.contains(id))
        return false;
    m_lovesInFlight.insert(id, {love.artist, love.title, love.loved});
    return true;
}

// A request that wasn't taken leaves things as they were: a kept unlove goes at the next sync.
void ServicesController::finishLove(const QString &record, const QString &song, bool taken) {
    const auto sent = m_lovesInFlight.constFind(unloveId(record, song));
    if (sent == m_lovesInFlight.cend())
        return;
    const LoveInFlight love = *sent;
    m_lovesInFlight.erase(sent);
    // Signed out, or into another account, since it was sent.
    if (!taken || record != lovedKey(record.section(u'/', 1, 1).mid(6)))
        return;
    recordLove(record, song, love.loved);
    const bool wanted = m_wantedLoves.value(song, love.loved);
    if (!love.loved && !wanted)
        dropKeptUnlove(record, song);
    if (wanted != love.loved)
        queueLove({love.artist, love.title, wanted, {record}});
}

QStringList ServicesController::lovedSongs(const QString &record) {
    return SettingsController::globalValue(record).toStringList();
}

bool ServicesController::hasLove(const QString &record, const QString &song) const {
    const auto sent = m_lovesInFlight.constFind(unloveId(record, song));
    return lovedSongs(record).contains(song) && (sent == m_lovesInFlight.cend() || sent->loved);
}

void ServicesController::recordLove(const QString &record, const QString &song, bool loved) {
    QStringList songs = lovedSongs(record);
    if (loved == songs.contains(song))
        QStringList songs = lovedSongs(record);
    if (loved == songs.contains(song))
        return;
    if (loved)
        songs.append(song);
    else
        songs.removeAll(song);
    SettingsController::setGlobalValue(record, songs);
}

QStringList ServicesController::signedInServices() const {
    QStringList services;
    for (auto it = m_scrobbleSessionKeys.cbegin(); it != m_scrobbleSessionKeys.cend(); ++it) {
        if (scrobbleNetwork(it.key()) && !it.value().isEmpty())
            services.append(it.key());
    }
    if (!m_listenBrainzToken.isEmpty())
        services.append(QStringLiteral("listenbrainz"));
    return services;
}

// Last.fm only takes plays from this app's key now, so likes go to the others and its recorded loves never unlove.
QStringList ServicesController::likeServices(QStringList services) {
    services.removeAll(QStringLiteral("lastfm"));
    return services;
}

QStringList ServicesController::lovingServices() const {
    QStringList services = signedInServices();
    services.removeIf([](const QString &service) {
        return !SettingsController::globalValue("scrobble/" + service + "_enabled", false).toBool();
    });
    return services;
}

void ServicesController::scrobbleTrack(const QVariantMap &track, qint64 timestampSec) {
    const auto [artist, title, album] = scrobbleFields(track);
    if (artist.isEmpty() || title.isEmpty())
        return;
    initScrobbleCredentials();
    QStringList to;
    for (const QString &service : lovingServices())
        to.append(lovedKey(service));
    if (to.isEmpty())
        return;
    // Loads waiting scrobbles first, so this goes after them.
    sendScrobbles();
    const qint64 at = timestampSec > 0 ? timestampSec : QDateTime::currentSecsSinceEpoch();
    m_scrobbles.append({artist, title, album, at, to});
    saveScrobbles();
    sendScrobbles();
}

void ServicesController::loadScrobbles() {
    const QString path = scrobbleOutboxFilePath();
    QFile file(path);
    if (!file.exists()) {
        m_scrobblesLoaded = true;
        return;
    }
    // Nothing is saved over the file until it reads.
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "[SCROBBLE] Waiting scrobbles could not be read.";
        return;
    }
    const QJsonDocument saved = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!saved.isArray()) {
        // Set aside under its own name, so a later failure can't replace it.
        const QString aside = path + "." + QString::number(QDateTime::currentSecsSinceEpoch()) + ".bad";
        if (QFile::rename(path, aside))
            m_scrobblesLoaded = true;
        else
            qWarning() << "[SCROBBLE] Damaged waiting scrobbles could not be moved aside.";
        return;
    }
    QList<Scrobble> scrobbles;
    for (const QJsonValue &value : saved.array()) {
        const QJsonObject o = value.toObject();
        scrobbles.append({o["artist"].toString(), o["title"].toString(), o["album"].toString(), o["at"].toInteger(),
                          o["to"].toVariant().toStringList()});
    }
    m_scrobbles = scrobbles + m_scrobbles;
    m_scrobblesLoaded = true;
}

void ServicesController::sendScrobbles() {
    // Not mid-pass, as loaded scrobbles go in front.
    if (!m_scrobblesLoaded && !m_scrobblesSending)
        loadScrobbles();
    if (m_scrobblesSending || m_scrobbles.isEmpty() || !onlineEnabled())
        return;
    initScrobbleCredentials();
    m_scrobblesSending = true;
    sendScrobble(0, {});
}

// An off or unanswering account holds its scrobbles for the pass, keeping order while others proceed.
void ServicesController::sendScrobble(qsizetype index, const QStringList &held) {
    if (index >= m_scrobbles.size() || !onlineEnabled()) {
        m_scrobblesSending = false;
        if (std::exchange(m_scrobblesAgain, false))
            sendScrobbles();
        return;
    }
    const Scrobble scrobble = m_scrobbles.at(index);
    // Starts at one, so it settles only after every account was asked.
    auto waiting = std::make_shared<int>(1);
    auto kept = std::make_shared<QStringList>();
    const auto settle = [this, index, held, waiting, kept] {
        if (--*waiting > 0)
            return;
        // A disconnect meanwhile dropped that account's share.
        kept->removeIf([this, index](const QString &record) { return !m_scrobbles.at(index).to.contains(record); });
        qsizetype next = index;
        if (kept->isEmpty()) {
            m_scrobbles.removeAt(index);
            saveScrobbles();
        } else {
            if (m_scrobbles[index].to != *kept) {
                m_scrobbles[index].to = *kept;
                saveScrobbles();
            }
            ++next;
        }
        QStringList stillHeld = held + *kept;
        stillHeld.removeDuplicates();
        // Queued, so a long run with nothing to send doesn't nest calls.
        QTimer::singleShot(0, this, [this, next, stillHeld] { sendScrobble(next, stillHeld); });
    };
    QMap<QString, QString> params{{"method", "track.scrobble"},
                                  {"artist", scrobble.artist},
                                  {"track", scrobble.title},
                                  {"timestamp", QString::number(scrobble.at)}};
    if (!scrobble.album.isEmpty())
        params.insert("album", scrobble.album);
    const QStringList enabled = lovingServices();
    // Accounts signed out or swapped since the play are skipped.
    for (const QString &service : signedInServices()) {
        const QString record = lovedKey(service);
        if (!scrobble.to.contains(record))
            continue;
        const bool listenBrainz = service == QLatin1String("listenbrainz");
        QNetworkReply *sent = nullptr;
        if (enabled.contains(service) && !held.contains(record) && !m_scrobbleSignInNeeded.contains(service)) {
            if (listenBrainz)
                sent = submitToListenBrainz("single", scrobble.artist, scrobble.title, scrobble.album, scrobble.at);
            else
                sent = postToScrobbleAccount(service, params);
        }
        if (!sent) {
            kept->append(record);
            continue;
        }
        ++*waiting;
        connect(
            sent, &QNetworkReply::finished, this,
            [this, sent, service, record, session = m_scrobbleSessionKeys.value(service), listenBrainz, kept, settle] {
                // No answer, 5xx or rate limits retry; refusals wouldn't change.
                const int status = sent->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status == 429) {
                    // After the reset the account names, or a minute.
                    const int resetIn = sent->rawHeader("X-RateLimit-Reset-In").toInt();
                    QTimer::singleShot((resetIn > 0 ? resetIn : 60) * 1000, this, &ServicesController::sendScrobbles);
                }
                bool retry = sent->error() != QNetworkReply::NoError && (status == 0 || status == 429 || status >= 500);
                // Errors 11, 16 and 29 mean later; after 9 the scrobbles wait for a new sign-in.
                if (!retry && !listenBrainz) {
                    const int error = QJsonDocument::fromJson(sent->readAll()).object().value("error").toInt();
                    retry = error == 9 || error == 11 || error == 16 || error == 29;
                    if (error == 9) {
                        // Not if the account signed in again meanwhile.
                        if (session == m_scrobbleSessionKeys.value(service))
                            setScrobbleSignInNeeded(service, true);
                    } else if (error == 29)
                        QTimer::singleShot(60 * 1000, this, &ServicesController::sendScrobbles);
                    else if (error != 0 && !retry)
                        qWarning().noquote() << "[SCROBBLE]" << service << "refused a scrobble, error" << error;
                }
                if (retry)
                    kept->append(record);
                settle();
            });
    }
    settle();
}

void ServicesController::dropWaitingScrobbles(const QString &service) {
    if (!m_scrobblesLoaded && !m_scrobblesSending)
        loadScrobbles();
    // A pass may be iterating, so it removes the emptied ones.
    for (Scrobble &scrobble : m_scrobbles)
        scrobble.to.removeAll(lovedKey(service));
    saveScrobbles();
}

void ServicesController::saveScrobbles() const {
    if (!m_scrobblesLoaded)
        return;
    QJsonArray scrobbles;
    for (const Scrobble &scrobble : m_scrobbles)
        scrobbles.append(QJsonObject{{"artist", scrobble.artist},
                                     {"title", scrobble.title},
                                     {"album", scrobble.album},
                                     {"at", scrobble.at},
                                     {"to", QJsonArray::fromStringList(scrobble.to)}});
    QSaveFile file(scrobbleOutboxFilePath());
    const QByteArray json = QJsonDocument(scrobbles).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
        qWarning() << "[SCROBBLE] Waiting scrobbles could not be saved.";
        // Else a restart reloads the last saved queue and sends scrobbles already accepted again.
        if (!std::exchange(m_scrobbleSaveRetry, true))
            QTimer::singleShot(30 * 1000, this, [this] {
                m_scrobbleSaveRetry = false;
                saveScrobbles();
            });
    }
}

void ServicesController::saveToListenBrainz(const QString &playlistId, const QString &name,
                                            const QVariantList &tracks) {
    initScrobbleCredentials();
    for (const PlaylistSave &save : std::as_const(m_playlistSaves))
        if (save.id == playlistId)
            return;
    PlaylistSave save{playlistId, name};
    // Radio stations aren't songs, so they don't count.
    for (const QVariant &track : tracks)
        if (track.toMap().value("format").toString().toUpper() != "STREAM")
            save.songs.append(track);
    save.recordings = QStringList(save.songs.size(), QString());
    save.token = m_listenBrainzToken;
    m_playlistSaves.append(save);
    emit listenBrainzSavingChanged();
    if (m_playlistSaves.size() == 1)
        runPlaylistSave();
}

QStringList ServicesController::listenBrainzSaving() const {
    QStringList ids;
    for (const PlaylistSave &save : m_playlistSaves)
        ids.append(save.id);
    return ids;
}

// Turned off, taken offline or signed out since it started.
bool ServicesController::playlistSaveOpen() const {
    const QString &token = m_playlistSaves.first().token;
    return onlineEnabled() && !token.isEmpty() && token == m_listenBrainzToken &&
           SettingsController::globalValue("scrobble/listenbrainz_enabled", false).toBool();
}

void ServicesController::runPlaylistSave() {
    if (m_playlistSaves.isEmpty())
        return;
    PlaylistSave &save = m_playlistSaves.first();
    QStringList found;
    for (const QString &recording : std::as_const(save.recordings))
        if (!recording.isEmpty())
            found.append(recording);
    const QString partway = tr("Saving stopped partway. The playlist on ListenBrainz has at least %1 of %n song(s).",
                               "", int(save.songs.size()))
                                .arg(save.added);
    // Made with every song in it, so it's saved even if ListenBrainz was turned off since.
    if (!save.mbid.isEmpty() && save.added >= found.size()) {
        finishPlaylistSave(tr("Saved %1 of %n song(s) to ListenBrainz", "", int(save.songs.size())).arg(found.size()));
        return;
    }
    if (!playlistSaveOpen()) {
        finishPlaylistSave(save.mbid.isEmpty()
                               ? tr("ListenBrainz was turned off or disconnected, so nothing was saved.")
                               : partway);
        return;
    }
    const QString signIn =
        tr("ListenBrainz didn't accept your sign-in, so nothing was saved. Connect again in Settings, Scrobbling.");

    if (save.looked < save.songs.size()) {
        QList<int> sent;
        int next = 0;
        const QJsonObject body = playlistLookupBody(save.songs, save.looked, sent, next);
        if (sent.isEmpty()) {
            save.looked = next;
            runPlaylistSave();
            return;
        }
        postPlaylistSave(QStringLiteral("/metadata/lookup/"), body,
                         [this, sent, next, signIn](int status, const QJsonDocument &answer) {
                             PlaylistSave &save = m_playlistSaves.first();
                             if (status == 401)
                                 return finishPlaylistSave(signIn);
                             if (status != 200 || !answer.isArray())
                                 return finishPlaylistSave(tr("Couldn't reach ListenBrainz, so nothing was saved."));
                             readPlaylistLookup(answer.array(), sent, save.recordings);
                             save.looked = next;
                             runPlaylistSave();
                         });
        return;
    }

    if (found.isEmpty()) {
        finishPlaylistSave(tr("ListenBrainz doesn't know any of these songs, so nothing was saved."));
        return;
    }

    if (save.mbid.isEmpty()) {
        postPlaylistSave(
            QStringLiteral("/playlist/create"), playlistTracksBody(found, 0, save.name),
            [this, found, signIn](int status, const QJsonDocument &answer) {
                PlaylistSave &save = m_playlistSaves.first();
                const QString mbid = answer.object().value("playlist_mbid").toString();
                if (playlistMaybeMade(status, mbid))
                    return finishPlaylistSave(
                        tr("ListenBrainz didn't answer. Check there for the playlist before you try again."));
                if (status == 401)
                    return finishPlaylistSave(signIn);
                if (status != 200 || mbid.isEmpty())
                    return finishPlaylistSave(tr("ListenBrainz couldn't save this playlist. Try again later."));
                save.mbid = mbid;
                save.added = qMin(int(found.size()), kPlaylistAddSize);
                runPlaylistSave();
            });
        return;
    }

    postPlaylistSave(QStringLiteral("/playlist/%1/item/add").arg(save.mbid), playlistTracksBody(found, save.added, {}),
                     [this, found, partway](int status, const QJsonDocument &) {
                         PlaylistSave &save = m_playlistSaves.first();
                         if (status != 200)
                             return finishPlaylistSave(partway);
                         save.added = qMin(int(found.size()), save.added + kPlaylistAddSize);
                         runPlaylistSave();
                     });
}

// One request a second; asked to slow down, it waits as long as ListenBrainz says and tries again. A status of 0
// means no answer.
void ServicesController::postPlaylistSave(const QString &path, const QJsonObject &body,
                                          const std::function<void(int, const QJsonDocument &)> &done) {
    QTimer::singleShot(listenBrainzDelay(), this, [this, path, body, done] {
        if (m_playlistSaves.isEmpty())
            return;
        if (!playlistSaveOpen())
            return runPlaylistSave();
        QNetworkRequest request = listenBrainzRequest(path, m_playlistSaves.first().token);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=utf-8");
        QNetworkReply *reply = trackReply(m_net->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact)));
        connect(reply, &QNetworkReply::finished, this, [this, reply, path, body, done] {
            reply->deleteLater();
            if (m_playlistSaves.isEmpty())
                return;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            PlaylistSave &save = m_playlistSaves.first();
            if (status == 429 && save.retries < 5) {
                ++save.retries;
                const int wait = qBound(1, reply->rawHeader("X-RateLimit-Reset-In").toInt(), 60) * 1000;
                m_nextListenBrainzAt = qMax(m_nextListenBrainzAt, QDateTime::currentMSecsSinceEpoch() + wait);
                postPlaylistSave(path, body, done);
                return;
            }
            save.retries = 0;
            if (status != 200)
                qWarning().noquote() << "[SCROBBLE] ListenBrainz playlist request failed" << status
                                     << reply->errorString();
            done(status, QJsonDocument::fromJson(reply->readAll()));
        });
    });
}

void ServicesController::finishPlaylistSave(const QString &message) {
    m_playlistSaves.removeFirst();
    emit listenBrainzSavingChanged();
    emit listenBrainzPlaylistSaved(message);
    runPlaylistSave();
}
