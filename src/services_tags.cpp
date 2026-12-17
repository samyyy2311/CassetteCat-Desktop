#include "services_controller.h"

#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>

#include <cstdlib>

namespace {
// Further off is another version, like a live take or radio edit.
constexpr qint64 kLengthToleranceMs = 3000;
constexpr int kMinimumScore = 90;

QString quotedTerm(QString value) {
    value.replace('\\', QStringLiteral("\\\\")).replace('"', QStringLiteral("\\\""));
    return '"' + value.trimmed() + '"';
}

QString creditedArtist(const QJsonArray &credits) {
    QString artist;
    for (const QJsonValue &credit : credits)
        artist += credit[QStringLiteral("name")].toString() + credit[QStringLiteral("joinphrase")].toString();
    return artist;
}

QString comparableText(QString value) {
    value = value.toLower().simplified();
    value.replace(QChar(0x2018), '\'')
        .replace(QChar(0x2019), '\'')
        .replace(QChar(0x201c), '"')
        .replace(QChar(0x201d), '"');
    return value;
}

bool isStudioAlbum(const QJsonObject &release) {
    const QJsonObject group = release[QStringLiteral("release-group")].toObject();
    return release[QStringLiteral("status")].toString() == QStringLiteral("Official") &&
           group[QStringLiteral("primary-type")].toString() == QStringLiteral("Album") &&
           group[QStringLiteral("secondary-types")].toArray().isEmpty();
}

QString sortableDate(const QJsonObject &release) {
    const QString date = release[QStringLiteral("date")].toString();
    return date.isEmpty() ? QStringLiteral("9999") : date;
}
} // namespace

int ServicesController::nextMusicBrainzSlotMs() {
    // Monotonic, as wall time can be set back.
    const qint64 now = QDeadlineTimer::current().deadline();
    m_nextMusicBrainzRequestMs = qMax(now, m_nextMusicBrainzRequestMs);
    const int delayMs = int(m_nextMusicBrainzRequestMs - now);
    // One a second on average; a little more stays clear.
    m_nextMusicBrainzRequestMs += 1100;
    return delayMs;
}

namespace {
// MusicBrainz often has several recordings of a song; one with the file's own title beats versions of it.
QList<QJsonObject> fittingRecordings(const QJsonObject &search, const QVariantMap &track) {
    const qint64 lengthMs = track.value("durationSeconds").toLongLong() * 1000;
    QList<QJsonObject> confident;
    for (const QJsonValue &value : search[QStringLiteral("recordings")].toArray()) {
        const QJsonObject recording = value.toObject();
        const qint64 recordingMs = recording[QStringLiteral("length")].toInteger();
        if (recording[QStringLiteral("score")].toInt() >= kMinimumScore &&
            (lengthMs <= 0 || recordingMs <= 0 || std::llabs(recordingMs - lengthMs) <= kLengthToleranceMs))
            confident.append(recording);
    }
    const QString title = comparableText(track.value("title").toString());
    QList<QJsonObject> fitting;
    for (const QJsonObject &recording : confident) {
        if (comparableText(recording[QStringLiteral("title")].toString()) == title)
            fitting.append(recording);
    }
    return fitting.isEmpty() ? confident : fitting;
}

// The original rather than a reissue.
struct EarliestRelease {
    QJsonObject recording;
    QJsonObject release;

    void offer(const QJsonObject &candidateRecording, const QJsonObject &candidateRelease) {
        if (!release.isEmpty() && sortableDate(candidateRelease) >= sortableDate(release))
            return;
        recording = candidateRecording;
        release = candidateRelease;
    }
};

void addReleaseTags(QVariantMap &tags, const QJsonObject &release) {
    const QJsonObject medium = release[QStringLiteral("media")].toArray().at(0).toObject();
    tags.insert("album", release[QStringLiteral("title")].toString());
    if (const QString releaseId = release[QStringLiteral("id")].toString(); !releaseId.isEmpty())
        tags.insert("releaseId", releaseId);
    if (const int year = release[QStringLiteral("date")].toString().left(4).toInt(); year > 0)
        tags.insert("year", year);
    const QJsonObject entry = medium[QStringLiteral("track")].toArray().at(0).toObject();
    if (const int number = entry[QStringLiteral("number")].toString().toInt(); number > 0)
        tags.insert("trackNumber", number);
    if (const int disc = medium[QStringLiteral("position")].toInt(); disc > 0)
        tags.insert("discNumber", disc);
}
} // namespace

QVariantMap ServicesController::musicBrainzTagsFrom(const QJsonObject &search, const QVariantMap &track) {
    const QList<QJsonObject> fitting = fittingRecordings(search, track);
    if (fitting.isEmpty())
        return {};
    // The file's own album, else the earliest studio album.
    const QString album = track.value("album").toString().trimmed();
    EarliestRelease named;
    EarliestRelease studio;
    for (const QJsonObject &recording : fitting) {
        for (const QJsonValue &releaseValue : recording[QStringLiteral("releases")].toArray()) {
            const QJsonObject release = releaseValue.toObject();
            if (!album.isEmpty() &&
                release[QStringLiteral("title")].toString().compare(album, Qt::CaseInsensitive) == 0)
                named.offer(recording, release);
            if (isStudioAlbum(release))
                studio.offer(recording, release);
        }
    }

    const EarliestRelease &chosen = named.release.isEmpty() ? studio : named;
    const QJsonObject recording = chosen.release.isEmpty() ? fitting.first() : chosen.recording;
    QVariantMap tags{{"title", recording[QStringLiteral("title")].toString()},
                     {"artist", creditedArtist(recording[QStringLiteral("artist-credit")].toArray())}};
    // Otherwise the release is a guess among compilations.
    if (!chosen.release.isEmpty())
        addReleaseTags(tags, chosen.release);
    return tags;
}

void ServicesController::findMusicBrainzTags(const QVariantMap &track) {
    const QString filePath = track.value("filePath").toString();
    const QString title = track.value("title").toString().trimmed();
    // An earlier lookup may still be retrying.
    m_tagLookups.remove(filePath);
    if (title.isEmpty()) {
        emit musicBrainzTagsReady(filePath, {}, {});
        return;
    }
    if (!onlineEnabled() || !serviceEnabled("archive")) {
        emit musicBrainzTagsReady(filePath, {}, QStringLiteral("off"));
        return;
    }
    QString query = QStringLiteral("recording:") + quotedTerm(title);
    if (const QString artist = track.value("artist").toString().trimmed(); !artist.isEmpty())
        query += QStringLiteral(" AND artist:") + quotedTerm(artist);
    QUrl url(QStringLiteral("https://musicbrainz.org/ws/2/recording"));
    url.setQuery(QUrlQuery{{"fmt", "json"}, {"limit", "25"}, {"query", query}});

    QNetworkRequest request = services::detail::request(url);
    m_tagLookups.insert(filePath, ++m_lastTagLookup);
    requestMusicBrainzTags(request, track, m_lastTagLookup, 0);
}

void ServicesController::requestMusicBrainzTags(const QNetworkRequest &request, const QVariantMap &track,
                                                quint64 lookup, int attempt) {
    const QString filePath = track.value("filePath").toString();
    QTimer::singleShot(nextMusicBrainzSlotMs(), this, [this, request, track, filePath, lookup, attempt] {
        if (m_tagLookups.value(filePath) != lookup)
            return;
        // A retry can come after services were turned off.
        if (!onlineEnabled() || !serviceEnabled("archive")) {
            emit musicBrainzTagsReady(filePath, {}, QStringLiteral("off"));
            return;
        }
        auto *reply = trackReply(m_net->get(request));
        connect(reply, &QNetworkReply::finished, this, [this, reply, request, track, filePath, lookup, attempt] {
            reply->deleteLater();
            if (m_tagLookups.value(filePath) != lookup)
                return;
            if (reply->error() == QNetworkReply::NoError) {
                emit musicBrainzTagsReady(
                    filePath, musicBrainzTagsFrom(QJsonDocument::fromJson(reply->readAll()).object(), track), {});
                return;
            }
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            // Other answers mean it can't be looked up.
            if (status != 0 && status != 429 && status < 500) {
                qWarning().noquote() << "[MUSICBRAINZ] lookup refused status=" << status << reply->errorString();
                emit musicBrainzTagsReady(filePath, {}, {});
                return;
            }
            // 5xx when busy, or no answer when the network dropped, get a few spaced retries.
            if (attempt < 3) {
                QTimer::singleShot(2000 * (attempt + 1), this, [this, request, track, lookup, attempt] {
                    requestMusicBrainzTags(request, track, lookup, attempt + 1);
                });
                return;
            }
            qWarning().noquote() << "[MUSICBRAINZ] lookup failed status=" << status << reply->errorString();
            emit musicBrainzTagsReady(filePath, {}, QStringLiteral("busy"));
        });
    });
}
