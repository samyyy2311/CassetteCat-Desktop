#include "services_controller.h"
#include "image_cache.h"

#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>

namespace {
QVariantList itunesCovers(const QJsonArray &results, QSet<QString> &seen) {
    QVariantList covers;
    for (const auto &val : results) {
        const auto obj = val.toObject();
        QString art100 = obj.value("artworkUrl100").toString();
        if (art100.isEmpty() || seen.contains(art100))
            continue;
        seen.insert(art100);

        QString fullArt = art100;
        fullArt.replace("100x100bb", "1200x1200bb");
        QString thumbArt = art100;
        thumbArt.replace("100x100bb", "300x300bb");

        QString releaseYear;
        const QString releaseDate = obj.value("releaseDate").toString();
        if (releaseDate.length() >= 4)
            releaseYear = releaseDate.left(4);

        QVariantMap item;
        item["album"] = obj.value("collectionName").toString();
        item["artist"] = obj.value("artistName").toString();
        item["year"] = releaseYear;
        item["thumbUrl"] = thumbArt;
        item["fullUrl"] = fullArt;
        item["resolution"] = "1200×1200";
        item["source"] = "iTunes";
        covers.append(item);
    }
    return covers;
}

QVariantList deezerCovers(const QJsonArray &data, QSet<QString> &seen) {
    QVariantList covers;
    for (const auto &val : data) {
        const auto obj = val.toObject();
        QString full = obj.value("cover_xl").toString();
        if (full.isEmpty())
            full = obj.value("cover_big").toString();
        if (full.isEmpty() || seen.contains(full))
            continue;
        seen.insert(full);

        QString thumb = obj.value("cover_medium").toString();
        if (thumb.isEmpty())
            thumb = full;

        QVariantMap item;
        item["album"] = obj.value("title").toString();
        item["artist"] = obj.value("artist").toObject().value("name").toString();
        item["year"] = "";
        item["thumbUrl"] = thumb;
        item["fullUrl"] = full;
        item["resolution"] = "1000×1000";
        item["source"] = "Deezer";
        covers.append(item);
    }
    return covers;
}

QVariantList archiveCovers(const QJsonArray &releases, QSet<QString> &seen) {
    QVariantList covers;
    for (const auto &val : releases) {
        const auto obj = val.toObject();
        const auto caaObj = obj.value("cover-art-archive").toObject();
        const auto rgCaa = obj.value("release-group").toObject().value("cover-art-archive").toObject();
        const bool hasCover = caaObj.value("front").toBool() || caaObj.value("artwork").toBool() ||
                              caaObj.value("count").toInt() > 0 || rgCaa.value("front").toBool() ||
                              rgCaa.value("artwork").toBool() || rgCaa.value("count").toInt() > 0;
        if (!hasCover)
            continue;

        const QString mbid = QUrl::toPercentEncoding(obj.value("id").toString());
        if (mbid.isEmpty())
            continue;

        const QString fullUrl = "https://coverartarchive.org/release/" + mbid + "/front";
        if (seen.contains(fullUrl))
            continue;
        seen.insert(fullUrl);

        const QString thumbUrl = "https://coverartarchive.org/release/" + mbid + "/front-500";

        QString releaseYear;
        const QString dateStr = obj.value("date").toString();
        if (dateStr.length() >= 4)
            releaseYear = dateStr.left(4);

        QString artistCreditName;
        const auto artistCredits = obj.value("artist-credit").toArray();
        for (const auto &creditVal : artistCredits) {
            const auto creditObj = creditVal.toObject();
            QString name = creditObj.value("name").toString();
            if (name.isEmpty()) {
                name = creditObj.value("artist").toObject().value("name").toString();
            }
            artistCreditName += name + creditObj.value("joinphrase").toString();
        }

        QVariantMap item;
        item["album"] = obj.value("title").toString();
        item["artist"] = artistCreditName;
        item["year"] = releaseYear;
        item["thumbUrl"] = thumbUrl;
        item["fullUrl"] = fullUrl;
        item["resolution"] = "Original";
        item["source"] = "Cover Art Archive";
        covers.append(item);
    }
    return covers;
}

// The switch in Settings for the service a cover comes from.
QString coverService(const QUrl &url) {
    const QString host = url.host();
    if (host.endsWith("coverartarchive.org"))
        return QStringLiteral("archive");
    if (host.endsWith("mzstatic.com"))
        return QStringLiteral("itunes");
    return host.endsWith("dzcdn.net") || host.endsWith("deezer.com") ? QStringLiteral("deezer") : QString();
}
} // namespace

bool ServicesController::isWholeImage(const QByteArray &image) {
    // Qt fills in the rest of a JPEG that was cut off, so its end marker has to follow its last picture data.
    if (image.startsWith("\xFF\xD8") && image.lastIndexOf("\xFF\xD9") < image.lastIndexOf("\xFF\xDA"))
        return false;
    return !QImage::fromData(image).isNull();
}

void ServicesController::searchAlbumCovers(const QString &album, const QString &artist) {
    if (!onlineEnabled() || album.trimmed().isEmpty()) {
        emit coverSearchResultsReady({});
        return;
    }

    const quint64 requestToken = ++m_coverRequestToken;
    if (!serviceEnabled("itunes")) {
        searchOtherCovers(requestToken, album, artist, {}, {});
        return;
    }

    QUrl url("https://itunes.apple.com/search");
    QUrlQuery query;
    query.addQueryItem("term", (album.trimmed() + ' ' + artist.trimmed()).trimmed());
    query.addQueryItem("entity", "album");
    query.addQueryItem("limit", "25");
    url.setQuery(query);

    QNetworkRequest request = services::detail::request(url);

    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, requestToken, album, artist]() {
        reply->deleteLater();
        if (requestToken != m_coverRequestToken)
            return;
        if (!onlineEnabled()) {
            emit coverSearchFailed(tr("Cover search needs a connection"));
            return;
        }

        QVariantList results;
        QSet<QString> seenUrls;
        if (serviceEnabled("itunes") && reply->error() == QNetworkReply::NoError)
            results =
                itunesCovers(QJsonDocument::fromJson(reply->readAll()).object().value("results").toArray(), seenUrls);
        searchOtherCovers(requestToken, album, artist, results, seenUrls);
    });
}

void ServicesController::searchOtherCovers(quint64 requestToken, const QString &album, const QString &artist,
                                           const QVariantList &results, const QSet<QString> &seen) {
    if (!serviceEnabled("deezer")) {
        searchArchiveCovers(requestToken, album, artist, results, seen);
        return;
    }
    QUrl deezerUrl("https://api.deezer.com/search/album");
    QUrlQuery deezerQuery;
    deezerQuery.addQueryItem("q", (album.trimmed() + ' ' + artist.trimmed()).trimmed());
    deezerQuery.addQueryItem("limit", "15");
    deezerUrl.setQuery(deezerQuery);

    QNetworkRequest deezerReq = services::detail::request(deezerUrl);

    auto *deezerReply = trackReply(m_net->get(deezerReq));
    connect(deezerReply, &QNetworkReply::finished, this,
            [this, deezerReply, requestToken, album, artist, results, seen]() {
                deezerReply->deleteLater();
                if (requestToken != m_coverRequestToken)
                    return;
                if (!onlineEnabled()) {
                    emit coverSearchFailed(tr("Cover search needs a connection"));
                    return;
                }

                QVariantList found = results;
                QSet<QString> seenUrls = seen;
                if (serviceEnabled("deezer") && deezerReply->error() == QNetworkReply::NoError)
                    found += deezerCovers(
                        QJsonDocument::fromJson(deezerReply->readAll()).object().value("data").toArray(), seenUrls);
                searchArchiveCovers(requestToken, album, artist, found, seenUrls);
            });
}

void ServicesController::searchArchiveCovers(quint64 requestToken, const QString &album, const QString &artist,
                                             const QVariantList &results, const QSet<QString> &seen, int retry) {
    if (!serviceEnabled("archive")) {
        emit coverSearchResultsReady(results);
        return;
    }

    QTimer::singleShot(nextMusicBrainzSlotMs(), this, [this, requestToken, album, artist, results, seen, retry]() {
        if (requestToken != m_coverRequestToken)
            return;
        if (!onlineEnabled()) {
            emit coverSearchFailed(tr("Cover search needs a connection"));
            return;
        }

        QUrl mbUrl("https://musicbrainz.org/ws/2/release");
        QUrlQuery mbQuery;
        mbQuery.addQueryItem("fmt", "json");
        mbQuery.addQueryItem("limit", "10");

        QString cleanAlbum = album.trimmed();
        cleanAlbum.replace("\"", "");
        QString cleanArtist = artist.trimmed();
        cleanArtist.replace("\"", "");

        QString queryStr = QString("release:\"%1\"").arg(cleanAlbum);
        if (!cleanArtist.isEmpty()) {
            queryStr += QString(" AND artist:\"%1\"").arg(cleanArtist);
        }
        mbQuery.addQueryItem("query", queryStr);
        mbUrl.setQuery(mbQuery);

        QNetworkRequest mbReq = services::detail::request(mbUrl);

        auto *mbReply = trackReply(m_net->get(mbReq));
        connect(mbReply, &QNetworkReply::finished, this,
                [this, mbReply, requestToken, album, artist, results, seen, retry]() {
                    mbReply->deleteLater();
                    if (requestToken != m_coverRequestToken)
                        return;
                    if (!onlineEnabled()) {
                        emit coverSearchFailed(tr("Cover search needs a connection"));
                        return;
                    }

                    const int statusCode = mbReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    if (statusCode == 503 && retry < 2) {
                        QTimer::singleShot(1100, this, [this, requestToken, album, artist, results, seen, retry]() {
                            searchArchiveCovers(requestToken, album, artist, results, seen, retry + 1);
                        });
                        return;
                    }

                    QVariantList found = results;
                    QSet<QString> seenUrls = seen;
                    if (serviceEnabled("archive") && mbReply->error() == QNetworkReply::NoError)
                        found += archiveCovers(
                            QJsonDocument::fromJson(mbReply->readAll()).object().value("releases").toArray(), seenUrls);
                    emit coverSearchResultsReady(found);
                });
    });
}

void ServicesController::applyAlbumCover(const QString &album, const QString &artist, const QString &imageUrl,
                                         const QString &filePath) {
    const QUrl url(imageUrl.trimmed());
    const QString service = coverService(url);
    const auto allowed = [this, service] { return onlineEnabled() && (service.isEmpty() || serviceEnabled(service)); };
    if (!allowed() || url.scheme() != u"https") {
        emit coverSearchFailed(tr("Failed to download cover image"));
        return;
    }

    QNetworkRequest request = services::detail::request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received) {
        if (received > 32 * 1024 * 1024)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, allowed, album, artist, filePath]() {
        reply->deleteLater();
        if (!allowed() || reply->error() != QNetworkReply::NoError) {
            emit coverSearchFailed(tr("Failed to download cover image"));
            return;
        }

        const QByteArray imageBytes = reply->readAll();
        // An error or sign-in page can come back in place of the cover, or a damaged one, and would be written into
        // the songs.
        if (!isWholeImage(imageBytes)) {
            emit coverSearchFailed(tr("Failed to download cover image"));
            return;
        }

        const QString key = "cover:" + album.trimmed().toLower() + ":" + artist.trimmed().toLower() + ":" +
                            QString::number(QDateTime::currentMSecsSinceEpoch());
        const QString savedUrl = saveCachedImage(imageBytes, key, false, "covers");
        if (savedUrl.isEmpty()) {
            emit coverSearchFailed(tr("Failed to save cover to local cache"));
            return;
        }

        emit coverApplied(album, artist, savedUrl, filePath);
    });
}
