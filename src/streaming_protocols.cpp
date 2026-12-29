#include "streaming_protocols.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QSysInfo>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>

namespace streaming::protocol {

namespace {

constexpr char kSubsonicVersion[] = "1.16.1";
constexpr char kClientName[] = "CassetteCat";
constexpr char kJellyfinVersion[] = "2.0.0";

qint64 addedTime(const QJsonValue &date) {
    const QDateTime time = QDateTime::fromString(date.toString(), Qt::ISODateWithMs);
    return time.isValid() ? time.toMSecsSinceEpoch() : 0;
}

QString formatTrackDuration(int totalSeconds) {
    if (totalSeconds <= 0) {
        return {};
    }
    return QString("%1:%2").arg(totalSeconds / 60).arg(totalSeconds % 60, 2, 10, QChar('0'));
}

// Resolved locally, never via public DNS.
bool isLocalName(const QString &host) {
    static const QStringList localSuffixes{".local", ".lan", ".home.arpa", ".internal", ".localdomain"};
    return host.compare("localhost", Qt::CaseInsensitive) == 0 ||
           std::any_of(localSuffixes.cbegin(), localSuffixes.cend(),
                       [&](const QString &suffix) { return host.endsWith(suffix, Qt::CaseInsensitive); });
}

bool isPrivateIpv4(quint32 ipv4) {
    const quint8 first = static_cast<quint8>(ipv4 >> 24);
    const quint8 second = static_cast<quint8>((ipv4 >> 16) & 0xff);
    // 100.64.0.0/10 is excluded: Tailscale uses it, but so do mobile carriers.
    return first == 10 || (first == 172 && second >= 16 && second <= 31) || (first == 192 && second == 168) ||
           (first == 169 && second == 254);
}

bool isPrivateIpv6(const Q_IPV6ADDR &ipv6) {
    return (ipv6.c[0] & 0xfe) == 0xfc || (ipv6.c[0] == 0xfe && (ipv6.c[1] & 0xc0) == 0x80);
}

} // namespace

bool isPrivateOrLocalHost(const QString &host) {
    const QString value = host.trimmed();
    if (value.isEmpty()) {
        return false;
    }
    if (isLocalName(value)) {
        return true;
    }
    QHostAddress address;
    if (!address.setAddress(value)) {
        return !value.contains('.');
    }
    if (address.isLoopback()) {
        return true;
    }
    bool isIpv4 = false;
    const quint32 ipv4 = address.toIPv4Address(&isIpv4);
    return isIpv4 ? isPrivateIpv4(ipv4) : isPrivateIpv6(address.toIPv6Address());
}

namespace {
// Hashed, so the server never sees the machine id.
QString installTag() {
    static const QString tag = QString::fromLatin1(
        QCryptographicHash::hash(QSysInfo::machineUniqueId(), QCryptographicHash::Sha256).toHex().left(6));
    return tag;
}
} // namespace

QString subsonicClientName() {
    const QString host = QSysInfo::machineHostName();
    return host.isEmpty() ? QStringLiteral("CassetteCat Desktop (%1)").arg(installTag())
                          : QStringLiteral("CassetteCat Desktop (%1, %2)").arg(host, installTag());
}

bool isThisSubsonicClient(const QString &client) {
    return client.startsWith(QLatin1String("CassetteCat Desktop (")) &&
           (client.endsWith(", " + installTag() + ")") || client.endsWith("(" + installTag() + ")"));
}

QString withoutTrailingSlashes(QString url) {
    while (url.endsWith('/')) {
        url.chop(1);
    }
    return url;
}

namespace {

bool isBareServerUrl(const QUrl &url) {
    const bool web = url.scheme().compare("http", Qt::CaseInsensitive) == 0 ||
                     url.scheme().compare("https", Qt::CaseInsensitive) == 0;
    return url.isValid() && !url.host().isEmpty() && web && url.userInfo().isEmpty() && !url.hasQuery() &&
           !url.hasFragment();
}

QString hostFromUnschemedUrl(const QString &value) {
    return QUrl("http://" + value).host();
}

} // namespace

bool isUnencryptedPublicUrl(const QString &raw) {
    const QUrl url(normalizeServerUrl(raw));
    return url.scheme().compare("http", Qt::CaseInsensitive) == 0 && !isPrivateOrLocalHost(url.host());
}

QString normalizeServerUrl(const QString &raw, int defaultPort) {
    QString url = withoutTrailingSlashes(raw.trimmed());
    if (url.isEmpty()) {
        return {};
    }
    if (!url.startsWith("http://", Qt::CaseInsensitive) && !url.startsWith("https://", Qt::CaseInsensitive)) {
        const QString host = hostFromUnschemedUrl(url);
        if (host.isEmpty()) {
            return {};
        }
        url.prepend(isPrivateOrLocalHost(host) ? "http://" : "https://");
    }

    const QUrl parsed(url);
    if (!isBareServerUrl(parsed)) {
        return {};
    }
    // https or a path means a web server on the usual port.
    if (defaultPort <= 0 || parsed.port() != -1 || !isPrivateOrLocalHost(parsed.host()) ||
        parsed.scheme().compare("https", Qt::CaseInsensitive) == 0 || !parsed.path().isEmpty()) {
        return withoutTrailingSlashes(parsed.toString());
    }
    QUrl withPort(parsed);
    withPort.setPort(defaultPort);
    return withoutTrailingSlashes(withPort.toString());
}

QString md5Hex(const QString &input) {
    return QString::fromLatin1(QCryptographicHash::hash(input.toUtf8(), QCryptographicHash::Md5).toHex());
}

QString randomSalt() {
    // The first 12 digits are random; the version digit follows.
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

SubsonicAuth subsonicPasswordAuth(const QString &username, const QString &password) {
    const QString salt = randomSalt();
    return {{"u", username}, {"t", md5Hex(password + salt)}, {"s", salt}};
}

SubsonicAuth subsonicKeyAuth(const QString &key) {
    return {{"apiKey", key}};
}

QString boundSubsonicSecret(const QString &base, const QString &secret) {
    return QChar(u'\x1f') + base + QChar(u'\x1f') + secret;
}

QString subsonicSecretFor(const QString &stored, const QString &base) {
    const qsizetype split = stored.indexOf(u'\x1f', 1);
    // Old saved passwords carry no address.
    if (!stored.startsWith(u'\x1f') || split < 0)
        return stored;
    return stored.mid(1, split - 1) == base ? stored.mid(split + 1) : QString();
}

QUrl subsonicUrl(const QString &base, const QString &endpoint, const SubsonicAuth &auth,
                 const QList<QPair<QString, QString>> &extra) {
    QUrl url(base + "/rest/" + endpoint);
    QUrlQuery q;
    for (const auto &item : auth)
        q.addQueryItem(item.first, item.second);
    q.addQueryItem("v", kSubsonicVersion);
    q.addQueryItem("c", subsonicClientName());
    q.addQueryItem("f", "json");
    for (const auto &item : extra) {
        q.addQueryItem(item.first, item.second);
    }
    url.setQuery(q);
    return url;
}

QJsonArray jsonArrayTolerant(const QJsonObject &object, const char *key) {
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isArray()) {
        return value.toArray();
    }
    if (value.isObject()) {
        return QJsonArray{value.toObject()};
    }
    return {};
}

QJsonObject parseSubsonicBody(const QByteArray &body) {
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) {
        return {{"_error", QString("Unreadable server response")}};
    }
    const QJsonObject response = doc.object().value("subsonic-response").toObject();
    if (response.value("status").toString() != "ok") {
        const QJsonObject error = response.value("error").toObject();
        const QString message = error.value("message").toString();
        return {{"_error", message.isEmpty() ? QString("Subsonic request failed") : message},
                {"_errorCode", error.value("code").toInt()}};
    }
    return response;
}

QVariantMap subsonicTrackMap(const QJsonObject &song, const QString &albumName, const QString &albumCover) {
    const QString id = song.value("id").toString();
    const int secs = song.value("duration").toVariant().toLongLong();
    QVariantMap track;
    track.insert("filePath", "subsonic:" + id);
    track.insert("fileName", song.value("title").toString());
    track.insert("title", song.value("title").toString());
    QString artist = song.value("artist").toString().trimmed();
    if (artist.isEmpty()) {
        artist = "Unknown Artist";
    }
    track.insert("artist", artist);
    const QString album = song.value("album").toString().trimmed();
    track.insert("album", album.isEmpty() ? (albumName.isEmpty() ? QString("Unknown Album") : albumName) : album);
    const QString genre = song.value("genre").toString().trimmed();
    track.insert("genre", genre.isEmpty() ? QString("Soundtrack") : genre);
    track.insert("durationSeconds", secs);
    track.insert("duration", formatTrackDuration(secs));
    track.insert("trackNumber", song.value("track").toInt());
    track.insert("discNumber", song.value("discNumber").toInt());
    track.insert("year", song.value("year").toInt());
    track.insert("dateAdded", addedTime(song.value("created")));
    track.insert("format", song.value("suffix").toString().toUpper());
    track.insert("source", QString("subsonic"));
    track.insert("remoteId", id);
    track.insert("isFavorite", song.contains("starred") && !song.value("starred").isNull());
    const QString cover = song.value("coverArt").toString();
    track.insert("remoteArtId", cover.isEmpty() ? albumCover : cover);
    return track;
}

// For a list cut short: the server's known songs it didn't reach are kept.
QVariantList tracksKeepingKnown(const QVariantList &loaded, const QVariantList &known, const QString &prefix) {
    QSet<QString> paths;
    for (const QVariant &entry : loaded)
        paths.insert(entry.toMap().value("filePath").toString());
    QVariantList tracks = loaded;
    for (const QVariant &entry : known) {
        const QString path = entry.toMap().value("filePath").toString();
        if (path.startsWith(prefix) && !paths.contains(path))
            tracks.append(entry);
    }
    return tracks;
}

// A known song not fetched again stays, unless its album loaded or the full album list no longer has it. With the list
// cut short there's no full list, as a missing album may just not have been reached.
QVariantList tracksAfterPartialRefresh(const QVariantList &loaded, const QVariantList &known,
                                       const QSet<QString> &loadedAlbums,
                                       const std::optional<QStringList> &listedAlbums) {
    QSet<QString> paths;
    for (const QVariant &entry : loaded)
        paths.insert(entry.toMap().value("filePath").toString());
    QVariantList tracks = loaded;
    for (const QVariant &entry : known) {
        const QVariantMap track = entry.toMap();
        const QString path = track.value("filePath").toString();
        // Old saved songs don't name their album.
        const QString album = track.value("remoteAlbumId").toString();
        if (path.startsWith("subsonic:") && !paths.contains(path) &&
            (album.isEmpty() || (!loadedAlbums.contains(album) && (!listedAlbums || listedAlbums->contains(album)))))
            tracks.append(entry);
    }
    return tracks;
}

QString jellyfinAuthHeader(const QString &deviceId, const QString &accessToken) {
    QString header = QString("MediaBrowser Client=\"%1\", Device=\"Desktop\", DeviceId=\"%2\", Version=\"%3\"")
                         .arg(kClientName, deviceId, kJellyfinVersion);
    if (!accessToken.isEmpty()) {
        header += QString(", Token=\"%1\"").arg(accessToken);
    }
    return header;
}

namespace {
QString joinedNames(const QJsonArray &values, const QString &field = {}) {
    QStringList names;
    for (const QJsonValue &value : values) {
        const QString name = (field.isEmpty() ? value.toString() : value.toObject().value(field).toString()).trimmed();
        if (!name.isEmpty())
            names << name;
    }
    return names.join(", ");
}

// Artists or ArtistItems, either may be missing.
QString jellyfinArtist(const QJsonObject &item) {
    for (const QString &artist :
         {joinedNames(item.value("Artists").toArray()), joinedNames(item.value("ArtistItems").toArray(), "Name"),
          item.value("AlbumArtist").toString().trimmed()}) {
        if (!artist.isEmpty())
            return artist;
    }
    return QStringLiteral("Unknown Artist");
}

QString jellyfinFormat(const QString &rawContainer) {
    const QString container = rawContainer.toUpper();
    static const std::pair<const char *, const char *> known[] = {
        {"M4A", "M4A"},   {"AAC", "M4A"}, {"MP4", "M4A"}, {"FLAC", "FLAC"}, {"MP3", "MP3"},
        {"OPUS", "OPUS"}, {"OGG", "OGG"}, {"WAV", "WAV"}, {"ALAC", "ALAC"},
    };
    for (const auto &[part, format] : known) {
        if (container.contains(part))
            return format;
    }
    const QString first = container.section(',', 0, 0).trimmed();
    return first.isEmpty() ? QStringLiteral("AUDIO") : first;
}
} // namespace

QVariantMap jellyfinTrackMap(const QJsonObject &item) {
    const QString id = item.value("Id").toString();
    const long long ticks = item.value("RunTimeTicks").toVariant().toLongLong();
    const int secs = static_cast<int>(ticks / 10000000LL);
    QVariantMap track;
    track.insert("filePath", "jellyfin:" + id);
    track.insert("fileName", item.value("Name").toString());
    track.insert("title", item.value("Name").toString());

    track.insert("artist", jellyfinArtist(item));

    const QString album = item.value("Album").toString().trimmed();
    track.insert("album", album.isEmpty() ? QString("Unknown Album") : album);

    const QJsonArray genres = item.value("Genres").toArray();
    track.insert("genre", genres.isEmpty() ? QString("Soundtrack") : genres.first().toString().trimmed());

    track.insert("durationSeconds", secs);
    track.insert("duration", formatTrackDuration(secs));

    track.insert("trackNumber", item.value("IndexNumber").toInt());
    track.insert("discNumber", item.value("ParentIndexNumber").toInt());
    track.insert("year", item.value("ProductionYear").toInt());
    track.insert("dateAdded", addedTime(item.value("DateCreated")));
    track.insert("format", jellyfinFormat(item.value("Container").toString()));

    track.insert("source", QString("jellyfin"));
    track.insert("remoteId", id);
    track.insert("isFavorite", item.value("UserData").toObject().value("IsFavorite").toBool(false));

    // Falls back to the album's picture.
    const QJsonObject imageTags = item.value("ImageTags").toObject();
    const bool hasPrimary = imageTags.contains("Primary") && !imageTags.value("Primary").isNull();
    track.insert("remoteArtId", hasPrimary ? id : item.value("AlbumId").toString());
    return track;
}

} // namespace streaming::protocol
