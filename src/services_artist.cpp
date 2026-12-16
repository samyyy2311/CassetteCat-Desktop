#include "services_controller.h"

#include "app_paths.h"
#include "app_settings.h"
#include "image_cache.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QStringList>
#include <QUrlQuery>

QString ServicesController::getArtistImage(const QString &artist) const {
    const QString key = canonicalArtistName(artist.trimmed());
    if (m_chosenArtistImages.contains(key))
        return m_chosenArtistImages.value(key) == chosenNoImage ? QString() : m_chosenArtistImages.value(key);
    return m_artistImages.value(key);
}

void ServicesController::setArtistSongTitles(std::function<QStringList(const QString &)> titles) {
    m_artistSongTitles = std::move(titles);
}

bool ServicesController::chooseArtistImage(const QString &artist, const QUrl &fileUrl) {
    QFile file(fileUrl.toLocalFile());
    QByteArray image = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    QBuffer buffer(&image);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const QImage decoded = reader.read();
    if (decoded.isNull())
        return false;
    bool png = fileUrl.toLocalFile().endsWith(".png", Qt::CaseInsensitive);
    // A phone's photo is often stored on its side with a note to turn it, which a small one kept as it is would lose.
    if (reader.transformation() != QImageIOHandler::TransformationNone) {
        QByteArray turned;
        QBuffer output(&turned);
        if (!output.open(QIODevice::WriteOnly) || !decoded.save(&output, "PNG"))
            return false;
        image = turned;
        png = true;
    }
    // Named by its content, so a picture chosen later isn't mistaken for this one already saved.
    const QString key = canonicalArtistName(artist.trimmed());
    const QString saved = saveCachedImage(
        image, "artist-chosen-" + key + QCryptographicHash::hash(image, QCryptographicHash::Sha1).toHex(), png,
        "artists");
    if (saved.isEmpty())
        return false;
    setChosenArtistImage(artist, saved);
    return true;
}

void ServicesController::hideArtistImage(const QString &artist) {
    setChosenArtistImage(artist, chosenNoImage);
}

void ServicesController::findArtistImageAgain(const QString &artist) {
    const QString key = canonicalArtistName(artist.trimmed());
    // A download is saved under the artist's name, so the picture found before would be taken for the new one.
    const QUrl found(m_artistImages.take(key));
    if (found.isLocalFile())
        QFile::remove(found.toLocalFile());
    SettingsController::removeGlobal("artist_images/" + key);
    m_chosenArtistImages.remove(key);
    forgetArtistSearch(key);
    SettingsController::removeGlobal("artist_images_chosen/" + key);
    emit artistImageLoaded(artist, {});
    fetchArtistImage(artist);
}

void ServicesController::forgetArtistSearch(const QString &key) {
    m_artistImageSearched.removeIf([&](const QString &search) { return search.section('+', 0, 0) == key; });
}

void ServicesController::setChosenArtistImage(const QString &artist, const QString &image) {
    const QString key = canonicalArtistName(artist.trimmed());
    m_chosenArtistImages.insert(key, image);
    SettingsController::setGlobalValue("artist_images_chosen/" + key, image);
    emit artistImageLoaded(artist, image == chosenNoImage ? QString() : image);
}

void ServicesController::fetchArtistBio(const QString &artist) {
    if (!onlineEnabled())
        return;
    const QString artistName = artist.trimmed();
    if (artistName.isEmpty())
        return;
    if (serviceEnabled("wiki")) {
        fetchWikipediaIntro(
            {artistName + " (band)", artistName + " (musician)", artistName + " (singer)", artistName}, 0,
            [this, artistName](const QString &bio) { emit artistBioLoaded(artistName, bio); },
            [this, artistName] { fetchArtistBioFromAudioDb(artistName); });
    } else if (serviceEnabled("audiodb")) {
        fetchArtistBioFromAudioDb(artistName);
    }
}

void ServicesController::fetchArtistImage(const QString &artist) {
    const QString artistName = artist.trimmed();
    const QString key = canonicalArtistName(artistName);
    if (m_chosenArtistImages.contains(key)) {
        emit artistImageLoaded(artistName, getArtistImage(artistName));
        return;
    }
    if (!onlineEnabled() || artistName.isEmpty())
        return;

    if (m_artistImages.contains(key)) {
        emit artistImageLoaded(artistName, m_artistImages.value(key));
        return;
    }

    const QString search =
        key + (serviceEnabled("deezer") ? "+deezer" : "") + (serviceEnabled("audiodb") ? "+audiodb" : "");
    if (m_artistImageSearched.contains(search))
        return;
    m_artistImageSearched.insert(search);

    if (!serviceEnabled("deezer")) {
        if (serviceEnabled("audiodb"))
            fetchArtistImageFromAudioDb(artistName);
        return;
    }

    QUrl url("https://api.deezer.com/search/artist");
    QUrlQuery q;
    q.addQueryItem("q", artistName);
    url.setQuery(q);

    QNetworkRequest request(url);
    request.setTransferTimeout(services::detail::requestTimeoutMs);
    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, artistName, key]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            forgetArtistSearch(key);
        if (!onlineEnabled() || !serviceEnabled("deezer"))
            return;
        const QJsonArray namesakes =
            reply->error() == QNetworkReply::NoError
                ? deezerNamesakes(QJsonDocument::fromJson(reply->readAll()).object().value("data").toArray(), key)
                : QJsonArray();
        if (namesakes.size() > 1 && m_artistSongTitles)
            pickDeezerArtist(artistName, namesakes, m_artistSongTitles(artistName).mid(0, 3));
        else
            useDeezerArtist(artistName, namesakes.isEmpty() ? QJsonObject() : namesakes.first().toObject());
    });
}

// The artists Deezer found under the name. Its search is fuzzy, and a missing portrait beats the wrong artist.
QJsonArray ServicesController::deezerNamesakes(const QJsonArray &artists, const QString &key) {
    QJsonArray namesakes;
    for (const QJsonValue &value : artists) {
        if (canonicalArtistName(value.toObject().value("name").toString()) == key)
            namesakes.append(value);
    }
    return namesakes;
}

// Of artists sharing a name, the one a few of the library's songs by that name are found under, or else the one with
// the most fans, as the others are mostly near-empty copies of the same artist.
void ServicesController::pickDeezerArtist(const QString &artist, const QJsonArray &namesakes,
                                          const QStringList &songTitles) {
    if (songTitles.isEmpty()) {
        useDeezerArtist(artist, mostFollowed(namesakes));
        return;
    }
    QUrl url("https://api.deezer.com/search/track");
    QUrlQuery q;
    q.addQueryItem("q", QStringLiteral("artist:\"%1\" track:\"%2\"").arg(artist, songTitles.first()));
    url.setQuery(q);
    QNetworkRequest request(url);
    request.setTransferTimeout(services::detail::requestTimeoutMs);
    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, artist, namesakes, songTitles]() {
        reply->deleteLater();
        if (!onlineEnabled() || !serviceEnabled("deezer"))
            return;
        if (reply->error() != QNetworkReply::NoError) {
            useDeezerArtist(artist, mostFollowed(namesakes));
            return;
        }
        for (const QJsonValue &track : QJsonDocument::fromJson(reply->readAll()).object().value("data").toArray()) {
            const QJsonValue id = track.toObject().value("artist").toObject().value("id");
            for (const QJsonValue &namesake : namesakes) {
                if (namesake.toObject().value("id") == id) {
                    useDeezerArtist(artist, namesake.toObject());
                    return;
                }
            }
        }
        pickDeezerArtist(artist, namesakes, songTitles.mid(1));
    });
}

QJsonObject ServicesController::mostFollowed(const QJsonArray &namesakes) {
    QJsonObject most;
    for (const QJsonValue &value : namesakes) {
        if (most.isEmpty() || value.toObject().value("nb_fan").toInt() > most.value("nb_fan").toInt())
            most = value.toObject();
    }
    return most;
}

// The artist's largest picture, or TheAudioDB's when Deezer only has its placeholder for artists without one.
void ServicesController::useDeezerArtist(const QString &artist, const QJsonObject &entry) {
    QString image;
    for (const char *size : {"picture_xl", "picture_big", "picture_medium"}) {
        image = entry.value(size).toString();
        if (!image.isEmpty())
            break;
    }
    if (image.isEmpty() || image.contains("/artist//") || image.contains("default-artist"))
        fetchArtistImageFromAudioDb(artist);
    else
        downloadArtistImage(artist, image, "deezer");
}

QString ServicesController::canonicalArtistName(const QString &artist) {
    QString canonical;
    for (const QChar character : artist.toLower()) {
        if (character.isLetterOrNumber())
            canonical.append(character);
    }
    // A name made only of symbols, such as "!!!", keeps them, in a form that can name a setting and no other name has.
    const QByteArray symbols = artist.trimmed().toUtf8().toHex();
    return canonical.isEmpty() && !symbols.isEmpty() ? '_' + QString::fromLatin1(symbols) : canonical;
}

void ServicesController::publishArtistImage(const QString &artist, const QString &imageUrl) {
    const QString key = canonicalArtistName(artist);
    m_artistImages.insert(key, imageUrl);
    SettingsController::setGlobalValue("artist_images/" + key, imageUrl);
    // A photo chosen, or none, while the download ran still comes first.
    emit artistImageLoaded(artist, getArtistImage(artist));
}

void ServicesController::fetchAlbumBio(const QString &album, const QString &artist) {
    if (!onlineEnabled() || !serviceEnabled("wiki"))
        return;
    const QString albumName = album.trimmed();
    if (albumName.isEmpty())
        return;
    const QString artistName = artist.trimmed();
    const QStringList queries = artistName.isEmpty()
                                    ? QStringList{albumName + " (album)"}
                                    : QStringList{albumName + " (" + artistName + " album)", albumName + " (album)"};
    fetchWikipediaIntro(
        queries, 0, [this, albumName](const QString &bio) { emit albumBioLoaded(albumName, bio); }, [] {});
}

void ServicesController::fetchWikipediaIntro(const QStringList &queries, int index,
                                             std::function<void(const QString &)> found,
                                             std::function<void()> missing) {
    if (!onlineEnabled() || !serviceEnabled("wiki") || index >= queries.size()) {
        missing();
        return;
    }

    QUrl url("https://en.wikipedia.org/w/api.php");
    QUrlQuery q;
    q.addQueryItem("action", "query");
    q.addQueryItem("format", "json");
    q.addQueryItem("prop", "extracts");
    q.addQueryItem("exintro", "true");
    q.addQueryItem("explaintext", "true");
    q.addQueryItem("redirects", "true");
    q.addQueryItem("titles", queries.at(index));
    url.setQuery(q);

    QNetworkRequest request = services::detail::request(url);
    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, queries, index, found, missing]() {
        reply->deleteLater();
        if (!onlineEnabled() || !serviceEnabled("wiki")) {
            missing();
            return;
        }
        if (reply->error() == QNetworkReply::NoError) {
            const auto pages =
                QJsonDocument::fromJson(reply->readAll()).object().value("query").toObject().value("pages").toObject();
            for (const auto &key : pages.keys()) {
                const QString extract = pages.value(key).toObject().value("extract").toString().trimmed();
                if (!extract.isEmpty()) {
                    found(extract);
                    return;
                }
            }
        }
        fetchWikipediaIntro(queries, index + 1, found, missing);
    });
}

void ServicesController::downloadArtistImage(const QString &artist, const QString &imageUrl, const QString &service) {
    const QString key = canonicalArtistName(artist);
    if (imageUrl.isEmpty() || !serviceEnabled(service) || m_artistImagePending.contains(key)) {
        return;
    }

    m_artistImagePending.insert(key);
    QNetworkRequest request{QUrl{imageUrl}};
    request.setTransferTimeout(services::detail::requestTimeoutMs);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, artist, key, service]() {
        m_artistImagePending.remove(key);
        reply->deleteLater();
        if (!onlineEnabled() || !serviceEnabled(service) || reply->error() != QNetworkReply::NoError) {
            forgetArtistSearch(key);
            return;
        }

        const QByteArray image = reply->readAll();
        if (image.size() <= 32 || image.size() > 3 * 1024 * 1024) {
            return;
        }
        // Named by its content, so a photo found again shows rather than the one cached on screen under the old name.
        const QString local = saveCachedImage(
            image, "artist-" + key + QCryptographicHash::hash(image, QCryptographicHash::Sha1).toHex(),
            reply->header(QNetworkRequest::ContentTypeHeader).toString().contains("png", Qt::CaseInsensitive),
            "artists");
        if (!local.isEmpty()) {
            publishArtistImage(artist, local);
        }
    });
}

void ServicesController::searchAudioDb(const QString &artist, std::function<void(const QJsonArray &)> handle) {
    if (!onlineEnabled() || !serviceEnabled("audiodb"))
        return;
    QUrl url("https://www.theaudiodb.com/api/v1/json/123/search.php");
    QUrlQuery q;
    q.addQueryItem("s", artist);
    url.setQuery(q);

    QNetworkRequest request(url);
    request.setTransferTimeout(services::detail::requestTimeoutMs);
    auto *reply = trackReply(m_net->get(request));
    connect(reply, &QNetworkReply::finished, this, [this, reply, artist, handle]() {
        reply->deleteLater();
        if (!onlineEnabled() || !serviceEnabled("audiodb") || reply->error() != QNetworkReply::NoError) {
            forgetArtistSearch(canonicalArtistName(artist));
            return;
        }
        handle(QJsonDocument::fromJson(reply->readAll()).object().value("artists").toArray());
    });
}

void ServicesController::fetchArtistImageFromAudioDb(const QString &artist) {
    searchAudioDb(artist, [this, artist](const QJsonArray &artists) {
        const QString key = canonicalArtistName(artist);
        for (const auto &value : artists) {
            const auto entry = value.toObject();
            if (canonicalArtistName(entry.value("strArtist").toString()) != key)
                continue;
            const QString image = entry.value("strArtistFanart").toString().isEmpty()
                                      ? entry.value("strArtistThumb").toString()
                                      : entry.value("strArtistFanart").toString();
            if (!image.isEmpty())
                downloadArtistImage(artist, image, "audiodb");
            return;
        }
    });
}

void ServicesController::fetchArtistBioFromAudioDb(const QString &artist) {
    searchAudioDb(artist, [this, artist](const QJsonArray &artists) {
        // Its search is fuzzy, and no biography beats someone else's.
        for (const QJsonValue &found : artists) {
            if (canonicalArtistName(found["strArtist"].toString()) != canonicalArtistName(artist))
                continue;
            const QString biography = found["strBiographyEN"].toString().trimmed();
            if (!biography.isEmpty()) {
                emit artistBioLoaded(artist, biography);
                return;
            }
        }
    });
}
