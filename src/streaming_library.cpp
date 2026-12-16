#include "streaming.h"

#include "app_paths.h"

#include "credential_vault.h"
#include "streaming_protocols.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QTimer>
#include <QUrlQuery>

#include <functional>
#include <memory>

using namespace streaming::protocol;

namespace {

constexpr int kSubsonicPageSize = 500;
constexpr int kJellyfinPageSize = 200;

} // namespace

void StreamingController::connectSubsonic(const QString &serverUrl, const QString &username, const QString &password,
                                          bool trustCert) {
    if (blackoutEnabled()) {
        emit serverFailed("subsonic", QString("Offline Blackout Mode is enabled."));
        return;
    }
    const QString base = normalizeServerUrl(serverUrl, 4533);
    const QString user = username.trimmed();
    if (base.isEmpty() || user.isEmpty() || password.isEmpty()) {
        emit serverFailed("subsonic", QString("Enter a valid server URL, username, and password."));
        return;
    }
    signInSubsonic(base, "ping.view", subsonicPasswordAuth(user, password), "subsonic", password, user, trustCert);
}

void StreamingController::connectSubsonicWithKey(const QString &serverUrl, const QString &key, bool trustCert) {
    if (blackoutEnabled()) {
        emit serverFailed("subsonic", QString("Offline Blackout Mode is enabled."));
        return;
    }
    const QString base = normalizeServerUrl(serverUrl, 4533);
    if (base.isEmpty() || key.trimmed().isEmpty()) {
        emit serverFailed("subsonic", tr("Enter a valid server URL and app key."));
        return;
    }
    // tokenInfo both checks the key and names the account it belongs to.
    signInSubsonic(base, "tokenInfo.view", subsonicKeyAuth(key.trimmed()), "subsonicKey", key.trimmed(), {}, trustCert);
}

void StreamingController::signInSubsonic(const QString &base, const QString &endpoint, const SubsonicAuth &auth,
                                         const QString &secretName, const QString &secret, const QString &username,
                                         bool trustCert) {
    const int attempt = ++m_subConnectToken;
    m_pendingCertDigests.clear();
    QNetworkRequest request(subsonicUrl(base, endpoint, auth));
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request), trustCert);
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        if (attempt != m_subConnectToken) {
            return;
        }
        const QByteArray body = reply->readAll();
        const QJsonObject response = parseSubsonicBody(body);
        if (response.contains("_error")) {
            QString message = reply->error() != QNetworkReply::NoError
                                  ? friendlyError(reply, response.value("_error").toString())
                                  : response.value("_error").toString();
            if (secretName == QLatin1String("subsonicKey")) {
                // OpenSubsonic answers 44 for a key it doesn't take; a server without app keys doesn't know tokenInfo.
                const int code = QJsonDocument::fromJson(body)["subsonic-response"]["error"]["code"].toInt();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (code == 44)
                    message = tr("This app key was revoked or isn't valid. Make a new one in your server's settings.");
                else if (code == 10 || code == 42 || code == 70 || status == 404)
                    message = tr("This server doesn't support app keys. Sign in with your password instead.");
            }
            setStatus("subsonic", false, message);
            emit serverFailed("subsonic", message);
            return;
        }
        const QString user =
            username.isEmpty() ? response.value("tokenInfo").toObject().value("username").toString() : username;
        if (user.isEmpty()) {
            const QString message = tr("The server didn't say which account this app key belongs to.");
            setStatus("subsonic", false, message);
            emit serverFailed("subsonic", message);
            return;
        }
        CredentialVault vault;
        // The other kind of sign-in goes too, or a key saved by an older version could still win over this one.
        const QString other =
            secretName == QLatin1String("subsonic") ? QStringLiteral("subsonicKey") : QStringLiteral("subsonic");
        if (!vault.saveSecret(secretName, boundSubsonicSecret(base, secret)) || !vault.clearSecret(other)) {
            const QString message = QString("Connected, but the sign-in couldn't be saved securely.");
            setStatus("subsonic", false, message);
            emit serverFailed("subsonic", message);
            return;
        }
        QSettings settings(m_settingsPath, QSettings::IniFormat);
        if (settings.value("stream/subsonicUrl").toString() != base ||
            settings.value("stream/subsonicUsername").toString() != user)
            removeProviderDownloads("subsonic:");
        settings.setValue("stream/subsonicUrl", base);
        settings.setValue("stream/subsonicUsername", user);
        settings.setValue("stream/subsonicTrustCert", trustCert);
        if (trustCert) {
            const QUrl url(base);
            const QString hostKey = QString("%1:%2").arg(url.host().toLower()).arg(url.port(443));
            const QString certDigest = m_pendingCertDigests.value(hostKey);
            if (!certDigest.isEmpty()) {
                settings.setValue("stream/subsonicCertDigest", certDigest);
            }
        } else {
            settings.remove("stream/subsonicCertDigest");
        }
        settings.setValue("stream/subsonicConnected", true);
        saveAwayUrl("subsonic", settings);
        settings.sync();
        // The address in use belonged to the server signed in before.
        m_activeBase.remove("subsonic");
        checkServerAddresses();
        setStatus("subsonic", true, QString());
        updateStatusTexts();
        emit serverConnected("subsonic", user);
        refreshLibrary();
    });
}

void StreamingController::refreshSubsonic(const QString &base, const SubsonicAuth &auth, int tokenSnapshot) {
    auto allIds = std::make_shared<QStringList>();
    auto albums = std::make_shared<QVariantList>();
    auto failed = std::make_shared<bool>(false);
    fetchSubsonicAlbumIds(base, auth, 0, allIds, albums, failed, tokenSnapshot);
}

void StreamingController::fetchSubsonicAlbumIds(const QString &base, const SubsonicAuth &auth, int offset,
                                                std::shared_ptr<QStringList> ids, std::shared_ptr<QVariantList> out,
                                                std::shared_ptr<bool> failed, int tokenSnapshot) {
    if (tokenSnapshot != m_subsonicRefreshToken)
        return;

    const QList<QPair<QString, QString>> extra = {
        {"type", "alphabeticalByName"},
        {"size", QString::number(kSubsonicPageSize)},
        {"offset", QString::number(offset)},
    };
    QNetworkRequest request(subsonicUrl(base, "getAlbumList2.view", auth, extra));
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        if (tokenSnapshot != m_subsonicRefreshToken)
            return;

        const QJsonObject response = parseSubsonicBody(reply->readAll());
        if (response.contains("_error") || reply->error() != QNetworkReply::NoError) {
            const QString message = reply->error() != QNetworkReply::NoError
                                        ? friendlyError(reply, response.value("_error").toString())
                                        : response.value("_error").toString();
            setStatus("subsonic", true, message);
            emit serverFailed("subsonic", message);
            finishRefreshStage("subsonic");
            return;
        }

        // An empty library still returns an albumList2 object; without one, keep the current tracks.
        if (!response.value("albumList2").isObject()) {
            const QString message = QString("Unexpected Subsonic response; keeping the previous library.");
            setStatus("subsonic", true, message);
            emit serverFailed("subsonic", message);
            finishRefreshStage("subsonic");
            return;
        }
        const QJsonArray page = jsonArrayTolerant(response.value("albumList2").toObject(), "album");
        // A server that ignores the offset sends the same page for ever.
        const bool repeated = !page.isEmpty() && ids->contains(page.last().toObject().value("id").toString());
        for (const QJsonValue &entry : page) {
            const QString id = entry.toObject().value("id").toString();
            if (!id.isEmpty() && !repeated)
                ids->append(id);
        }
        if (page.size() < kSubsonicPageSize || repeated) {
            fetchSubsonicAlbum(base, auth, ids, out, std::make_shared<int>(0), std::make_shared<int>(0), failed,
                               tokenSnapshot);
        } else {
            fetchSubsonicAlbumIds(base, auth, offset + kSubsonicPageSize, ids, out, failed, tokenSnapshot);
        }
    });
}

void StreamingController::fetchSubsonicAlbum(const QString &base, const SubsonicAuth &auth,
                                             std::shared_ptr<QStringList> ids, std::shared_ptr<QVariantList> out,
                                             std::shared_ptr<int> nextIndex, std::shared_ptr<int> activeRequests,
                                             std::shared_ptr<bool> failed, int tokenSnapshot) {
    if (tokenSnapshot != m_subsonicRefreshToken)
        return;
    if (*nextIndex >= ids->size() && *activeRequests == 0) {
        if (*failed) {
            // What did load is used, and songs known before stay in case they're on an album that didn't.
            QSet<QString> loaded;
            for (const QVariant &track : std::as_const(*out))
                loaded.insert(track.toMap().value("filePath").toString());
            QVariantList tracks = *out;
            for (const QVariant &track : std::as_const(m_remoteTracks)) {
                const QString path = track.toMap().value("filePath").toString();
                if (path.startsWith("subsonic:") && !loaded.contains(path))
                    tracks.append(track);
            }
            replaceProviderTracks("subsonic:", tracks);
            const QString message = tr("Some albums couldn't be loaded. Refresh to try them again.");
            setStatus("subsonic", true, message);
            emit serverFailed("subsonic", message);
        } else {
            replaceProviderTracks("subsonic:", *out);
            setStatus("subsonic", true, QString());
        }
        finishRefreshStage("subsonic");
        return;
    }

    while (*nextIndex < ids->size() && *activeRequests < 6) {
        const QString id = ids->at((*nextIndex)++);
        ++*activeRequests;

        QNetworkRequest request(subsonicUrl(base, "getAlbum.view", auth, {{"id", id}}));
        request.setTransferTimeout(streaming::detail::requestTimeoutMs);
        QNetworkReply *reply = trackReply(m_net->get(request));
        connect(reply, &QNetworkReply::finished, this, [=, this] {
            if (tokenSnapshot != m_subsonicRefreshToken)
                return;

            --*activeRequests;
            const QJsonObject response = parseSubsonicBody(reply->readAll());
            if (response.contains("_error") || reply->error() != QNetworkReply::NoError) {
                // Each album gets a second try, after the rest.
                if (ids->count(id) == 1)
                    ids->append(id);
                else
                    *failed = true;
            } else {
                const QJsonObject album = response.value("album").toObject();
                const QString name = album.value("name").toString();
                const QString cover = album.value("coverArt").toString();
                for (const QJsonValue &entry : jsonArrayTolerant(album, "song")) {
                    const QJsonObject song = entry.toObject();
                    if (song.value("id").toString().isEmpty())
                        continue;

                    QVariantMap track = subsonicTrackMap(song, name.isEmpty() ? QString("Unknown Album") : name, cover);
                    const QString artId = track.value("remoteArtId").toString();
                    if (!artId.isEmpty()) {
                        m_remoteArtSource.insert(
                            track.value("filePath").toString(),
                            subsonicUrl(base, "getCoverArt.view", auth, {{"id", artId}, {"size", "500"}}).toString());
                    }
                    out->append(track);
                }
            }

            fetchSubsonicAlbum(base, auth, ids, out, nextIndex, activeRequests, failed, tokenSnapshot);
        });
    }
}

void StreamingController::connectJellyfin(const QString &serverUrl, const QString &username, const QString &password,
                                          bool trustCert) {
    if (blackoutEnabled()) {
        emit serverFailed("jellyfin", QString("Offline Blackout Mode is enabled."));
        return;
    }
    const QString base = normalizeServerUrl(serverUrl, 8096);
    const QString user = username.trimmed();
    if (base.isEmpty() || user.isEmpty() || password.isEmpty()) {
        emit serverFailed("jellyfin", QString("Enter a valid server URL, username, and password."));
        return;
    }
    const int attempt = ++m_jellyConnectToken;
    m_pendingCertDigests.clear();
    QNetworkRequest request = jellyfinRequest(QUrl(base + "/Users/AuthenticateByName"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QJsonObject payload;
    payload.insert("Username", user);
    payload.insert("Pw", password);
    QNetworkReply *reply =
        trackReply(m_net->post(request, QJsonDocument(payload).toJson(QJsonDocument::Compact)), trustCert);
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        if (attempt != m_jellyConnectToken) {
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            const QString message = friendlyError(reply, QString("Couldn't connect"));
            setStatus("jellyfin", false, message);
            emit serverFailed("jellyfin", message);
            return;
        }
        const QJsonObject result = QJsonDocument::fromJson(reply->readAll()).object();
        const QString accessToken = result.value("AccessToken").toString();
        const QJsonObject userObj = result.value("User").toObject();
        if (accessToken.isEmpty() || userObj.value("Id").toString().isEmpty()) {
            const QString message = QString("Login failed. Check the username and password.");
            setStatus("jellyfin", false, message);
            emit serverFailed("jellyfin", message);
            return;
        }
        completeJellyfinLogin(base, result, trustCert);
    });
}

void StreamingController::completeJellyfinLogin(const QString &base, const QJsonObject &result, bool trustCert) {
    const QString accessToken = result.value("AccessToken").toString();
    const QJsonObject user = result.value("User").toObject();
    const QString userId = user.value("Id").toString();
    // A Quick Connect sign-in ends here too, so a failure lets the form sign in again.
    const auto fail = [this](const QString &message) {
        m_jellyfinQuickConnecting = false;
        m_jellyfinQuickConnectCode.clear();
        emit jellyfinQuickConnectChanged();
        setStatus("jellyfin", false, message);
        emit serverFailed("jellyfin", message);
    };
    if (accessToken.isEmpty() || userId.isEmpty()) {
        fail(QString("Login failed. Check the username and password."));
        return;
    }

    CredentialVault vault;
    if (!vault.saveSecret("jellyfin", accessToken)) {
        fail(QString("Connected, but the access token couldn't be saved securely."));
        return;
    }

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (settings.value("stream/jellyfinUrl").toString() != base ||
        settings.value("stream/jellyfinUserId").toString() != userId)
        removeProviderDownloads("jellyfin:");
    settings.setValue("stream/jellyfinUrl", base);
    settings.setValue("stream/jellyfinUsername", user.value("Name").toString());
    settings.setValue("stream/jellyfinUserId", userId);
    settings.setValue("stream/jellyfinServerId", result.value("ServerId").toString());
    settings.setValue("stream/jellyfinTrustCert", trustCert);
    if (trustCert) {
        const QUrl url(base);
        const QString hostKey = QString("%1:%2").arg(url.host().toLower()).arg(url.port(443));
        const QString certDigest = m_pendingCertDigests.value(hostKey);
        if (!certDigest.isEmpty()) {
            settings.setValue("stream/jellyfinCertDigest", certDigest);
        }
    } else {
        settings.remove("stream/jellyfinCertDigest");
    }
    settings.setValue("stream/jellyfinConnected", true);
    saveAwayUrl("jellyfin", settings);
    settings.sync();
    m_activeBase.remove("jellyfin");
    checkServerAddresses();
    m_jellyfinQuickConnecting = false;
    m_jellyfinQuickConnectCode.clear();
    emit jellyfinQuickConnectChanged();
    setStatus("jellyfin", true, QString());
    updateStatusTexts();
    emit serverConnected("jellyfin", user.value("Name").toString());
    refreshLibrary();
}

void StreamingController::startJellyfinQuickConnect(const QString &serverUrl, bool trustCert) {
    cancelJellyfinQuickConnect();
    if (blackoutEnabled()) {
        emit serverFailed("jellyfin", QString("Offline Blackout Mode is enabled."));
        return;
    }

    const QString base = normalizeServerUrl(serverUrl, 8096);
    if (base.isEmpty()) {
        emit serverFailed("jellyfin", QString("Enter a valid Jellyfin server URL."));
        return;
    }

    const int attempt = ++m_jellyfinQuickConnectToken;
    m_pendingCertDigests.clear();
    m_jellyfinQuickConnecting = true;
    m_jellyfinQuickConnectCode.clear();
    emit jellyfinQuickConnectChanged();

    QNetworkRequest request = jellyfinRequest(QUrl(base + "/QuickConnect/Initiate"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = trackReply(m_net->post(request, QByteArray("{}")), trustCert);
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        if (attempt != m_jellyfinQuickConnectToken)
            return;
        const bool answered = reply->error() == QNetworkReply::NoError;
        const QJsonObject result = answered ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject();
        const QString secret = result.value("Secret").toString();
        const QString code = result.value("Code").toString();
        if (secret.isEmpty() || code.isEmpty()) {
            m_jellyfinQuickConnecting = false;
            emit jellyfinQuickConnectChanged();
            const QString message = answered
                                        ? QString("Quick Connect is disabled or unavailable on this server.")
                                        : friendlyError(reply, QString("Quick Connect is unavailable on this server."));
            setStatus("jellyfin", false, message);
            emit serverFailed("jellyfin", message);
            return;
        }

        m_jellyfinQuickConnectCode = code;
        emit jellyfinQuickConnectChanged();
        pollJellyfinQuickConnect(base, secret, attempt, trustCert, 0);
    });
}

// Asks every two seconds, for up to four minutes, whether the code was approved in another Jellyfin app.
void StreamingController::pollJellyfinQuickConnect(const QString &base, const QString &secret, int attempt,
                                                   bool trustCert, int count) {
    if (attempt != m_jellyfinQuickConnectToken)
        return;
    if (count >= 120) {
        cancelJellyfinQuickConnect();
        const QString message = tr("The Quick Connect code expired before it was approved. Try again for a new one.");
        setStatus("jellyfin", false, message);
        emit serverFailed("jellyfin", message);
        return;
    }
    QTimer::singleShot(2000, this, [=, this] {
        if (attempt != m_jellyfinQuickConnectToken)
            return;
        QNetworkRequest check(QUrl(base + "/QuickConnect/Connect?Secret=" + QUrl::toPercentEncoding(secret)));
        check.setTransferTimeout(streaming::detail::requestTimeoutMs);
        QNetworkReply *statusReply = trackReply(m_net->get(check), trustCert);
        connect(statusReply, &QNetworkReply::finished, this, [=, this] {
            if (attempt != m_jellyfinQuickConnectToken)
                return;
            const QJsonObject status = QJsonDocument::fromJson(statusReply->readAll()).object();
            if (statusReply->error() == QNetworkReply::NoError && status.value("Authenticated").toBool())
                authenticateJellyfinQuickConnect(base, secret, attempt, trustCert);
            else
                pollJellyfinQuickConnect(base, secret, attempt, trustCert, count + 1);
        });
    });
}

void StreamingController::authenticateJellyfinQuickConnect(const QString &base, const QString &secret, int attempt,
                                                           bool trustCert) {
    QNetworkRequest auth(QUrl(base + "/Users/AuthenticateWithQuickConnect"));
    auth.setTransferTimeout(streaming::detail::requestTimeoutMs);
    auth.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const QJsonObject payload{{"Secret", secret}};
    QNetworkReply *authReply =
        trackReply(m_net->post(auth, QJsonDocument(payload).toJson(QJsonDocument::Compact)), trustCert);
    connect(authReply, &QNetworkReply::finished, this, [=, this] {
        if (attempt != m_jellyfinQuickConnectToken)
            return;
        if (authReply->error() != QNetworkReply::NoError) {
            cancelJellyfinQuickConnect();
            const QString message = friendlyError(authReply, QString("Quick Connect authorization failed."));
            setStatus("jellyfin", false, message);
            emit serverFailed("jellyfin", message);
            return;
        }
        completeJellyfinLogin(base, QJsonDocument::fromJson(authReply->readAll()).object(), trustCert);
    });
}

void StreamingController::cancelJellyfinQuickConnect() {
    ++m_jellyfinQuickConnectToken;
    if (!m_jellyfinQuickConnecting && m_jellyfinQuickConnectCode.isEmpty())
        return;
    m_jellyfinQuickConnecting = false;
    m_jellyfinQuickConnectCode.clear();
    emit jellyfinQuickConnectChanged();
}

void StreamingController::refreshJellyfin(const QString &base, const QString &userId, const QString &accessToken,
                                          int tokenSnapshot) {
    fetchJellyfinPage(base, userId, accessToken, 0, std::make_shared<QVariantList>(), tokenSnapshot);
}

void StreamingController::fetchJellyfinPage(const QString &base, const QString &userId, const QString &accessToken,
                                            int startIndex, std::shared_ptr<QVariantList> out, int tokenSnapshot) {
    if (tokenSnapshot != m_jellyfinRefreshToken)
        return;

    QUrl url(base + "/Users/" + userId + "/Items");
    QUrlQuery q;
    q.addQueryItem("IncludeItemTypes", "Audio");
    q.addQueryItem("Recursive", "true");
    q.addQueryItem("SortBy", "SortName");
    q.addQueryItem("Fields", "Genres,ProductionYear,Artists,ArtistItems,AlbumArtist,Album,AlbumId,AlbumPrimaryImageTag,"
                             "ImageTags,MediaSources,UserData");
    q.addQueryItem("StartIndex", QString::number(startIndex));
    q.addQueryItem("Limit", QString::number(kJellyfinPageSize));
    url.setQuery(q);

    QNetworkReply *reply = trackReply(m_net->get(jellyfinRequest(url, accessToken)));
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        if (tokenSnapshot != m_jellyfinRefreshToken)
            return;

        if (reply->error() != QNetworkReply::NoError) {
            const QString message = friendlyError(reply, QString("Couldn't load the Jellyfin library."));
            setStatus("jellyfin", true, message);
            emit serverFailed("jellyfin", message);
            finishRefreshStage("jellyfin");
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject() || !doc.object().value("Items").isArray()) {
            const QString message = QString("Couldn't parse the Jellyfin library response.");
            setStatus("jellyfin", true, message);
            emit serverFailed("jellyfin", message);
            finishRefreshStage("jellyfin");
            return;
        }

        const QJsonArray items = doc.object().value("Items").toArray();
        // A server that ignores StartIndex sends the same page for ever.
        const bool repeated =
            !items.isEmpty() && !out->isEmpty() &&
            out->last().toMap().value("remoteId").toString() == items.last().toObject().value("Id").toString();
        for (const QJsonValue &entry : repeated ? QJsonArray() : items) {
            const QJsonObject item = entry.toObject();
            if (item.value("Id").toString().isEmpty())
                continue;

            QVariantMap track = jellyfinTrackMap(item);
            const QString artItem = track.value("remoteArtId").toString();
            if (!artItem.isEmpty()) {
                QUrl artUrl(base + "/Items/" + QUrl::toPercentEncoding(artItem) + "/Images/Primary");
                QUrlQuery aq;
                aq.addQueryItem("api_key", accessToken);
                aq.addQueryItem("fillWidth", "500");
                aq.addQueryItem("fillHeight", "500");
                aq.addQueryItem("cropWhitespace", "true");
                aq.addQueryItem("quality", "90");
                artUrl.setQuery(aq);
                m_remoteArtSource.insert(track.value("filePath").toString(), artUrl.toString());
            }
            out->append(track);
        }

        if (items.size() < kJellyfinPageSize || repeated) {
            replaceProviderTracks("jellyfin:", *out);
            setStatus("jellyfin", true, QString());
            finishRefreshStage("jellyfin");
            return;
        }

        fetchJellyfinPage(base, userId, accessToken, startIndex + kJellyfinPageSize, out, tokenSnapshot);
    });
}
