#include "listening_import.h"

#include "library_controller.h"
#include "self_check.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtEndian>

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

Listen::Listen(const QJsonObject &entry)
    : at(static_cast<qint64>(entry.value("at").toDouble())), ms(static_cast<qint64>(entry.value("ms").toDouble())),
      path(entry.value("path").toString()), title(entry.value("title").toString()),
      artist(entry.value("artist").toString()), album(entry.value("album").toString()),
      genre(entry.value("genre").toString()), plays(entry.value("plays").toInt(1)), monthTotal(entry.contains("plays")),
      counted(entry.value("counted").toBool(true)), imported(entry.contains("imported")),
      fromPhone(entry.contains("device")) {}

QJsonObject Listen::toJson() const {
    QJsonObject entry{{"at", at},         {"ms", ms},       {"path", path},  {"title", title},
                      {"artist", artist}, {"album", album}, {"genre", genre}};
    if (monthTotal)
        entry.insert("plays", plays);
    if (!counted)
        entry.insert("counted", false);
    if (imported)
        entry.insert("imported", true);
    if (fromPhone)
        entry.insert("device", "phone");
    return entry;
}

namespace listening_import {
namespace {

constexpr qint64 hourMs = 3'600'000;
// A few hundred megabytes at most; larger isn't one and would fill memory.
constexpr qint64 kMaxHistoryFile = qint64(1) << 29;
// Untimed plays are spaced like songs, so they don't read as repeats.
constexpr qint64 slotMs = 180'000;
// Same-song plays this close are one, however each file timed it.
constexpr qint64 samePlayMs = 75'000;
// Kept, it would count a day as one with music.
constexpr qint64 heardMs = 1000;

bool countsAsPlay(qint64 listenedMs, qint64 durationMs) {
    return listenedMs >= (durationMs > 0 ? durationMs * 9 / 10 : 30'000);
}

QString songKey(const QString &title, const QString &artist) {
    return LibraryController::matchKey({{"title", title}, {"artist", artist}});
}

// Plain times in exports are UTC.
qint64 parseTime(const QString &text) {
    QString value = text.trimmed();
    if (value.size() > 10 && value.at(10) == ' ')
        value[10] = 'T';
    // As UTC, as local time skips an hour at clock changes.
    static const QRegularExpression zone(QStringLiteral("(Z|[+-]\\d{2}:?\\d{2})$"));
    if (!zone.match(value).hasMatch())
        value += 'Z';
    const QDateTime time = QDateTime::fromString(value, Qt::ISODateWithMs);
    return time.isValid() ? time.toMSecsSinceEpoch() : 0;
}

QString text(const QJsonObject &record, const QString &key) {
    return record.value(key).toString().trimmed();
}

// Some exports write numbers as strings.
qint64 number(const QJsonObject &record, const QString &key) {
    const QJsonValue value = record.value(key);
    const double number = value.isString() ? value.toString().toDouble() : value.toDouble();
    // Beyond any real time, and safe to scale seconds to ms.
    return std::isfinite(number) && std::abs(number) < 1e15 ? static_cast<qint64>(number) : 0;
}

// Same bounds as a JSON number.
qint64 cellNumber(const QString &cell) {
    const qint64 number = cell.toLongLong();
    return number > -qint64(1e15) && number < qint64(1e15) ? number : 0;
}

// Quoted fields may hold commas, quotes and line breaks.
QList<QStringList> csvRows(const QString &csv) {
    QList<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false;
    const auto endRow = [&] {
        row.append(field);
        field.clear();
        if (std::any_of(row.cbegin(), row.cend(), [](const QString &cell) { return !cell.isEmpty(); }))
            rows.append(row);
        row.clear();
    };
    for (qsizetype i = 0; i < csv.size(); ++i) {
        const QChar c = csv.at(i);
        if (quoted && c == '"' && i + 1 < csv.size() && csv.at(i + 1) == '"') {
            field += '"';
            ++i;
        } else if (c == '"') {
            quoted = !quoted;
        } else if (quoted) {
            field += c;
        } else if (c == ',') {
            row.append(field);
            field.clear();
        } else if (c == '\n' || c == '\r') {
            endRow();
            if (c == '\r' && i + 1 < csv.size() && csv.at(i + 1) == '\n')
                ++i;
        } else {
            field += c;
        }
    }
    endRow();
    return rows;
}

bool isHistoryFile(const QString &path) {
    static const QRegularExpression spotifyPlaylists(QStringLiteral("^playlist\\d*\\.json$"));
    const QString name = path.section('/', -1);
    return name.startsWith("streaming_history_audio") || name.startsWith("endsong") ||
           (name.startsWith("streaminghistory") && !name.contains("podcast") && !name.contains("video")) ||
           name == "apple music - play history daily tracks.csv" || name == "apple music play activity.csv" ||
           name == "watch-history.json" || name == "apple music library playlists.json" ||
           name == "apple music library tracks.json" || spotifyPlaylists.match(name).hasMatch() ||
           (name.endsWith(".jsonl") && path.contains("listens/"));
}

struct DailyRow {
    QString title;
    QString artist;
    QList<qint64> hours;
    int plays;
    qint64 ms;

    QString identity() const {
        QStringList parts{title, artist, QString::number(plays), QString::number(ms)};
        for (const qint64 hour : hours)
            parts.append(QString::number(hour));
        return parts.join(QChar(0x1f));
    }
};

struct ZipMember {
    QString path;
    quint16 method;
    quint32 compressedSize;
    quint32 offset;
};

// Declared sizes aren't trusted, as a hostile zip can claim anything.
QList<ZipMember> zipMembers(QIODevice *device) {
    const auto word = [](const QByteArray &data, qsizetype at) {
        return qFromLittleEndian<quint16>(data.constData() + at);
    };
    const auto dword = [](const QByteArray &data, qsizetype at) {
        return qFromLittleEndian<quint32>(data.constData() + at);
    };
    // The end record is last, followed by up to a 64 KB comment.
    device->seek(qMax<qint64>(0, device->size() - 22 - 65535));
    const QByteArray tail = device->readAll();
    // A comment can contain the signature, so take the one whose comment ends the file, else the last.
    const qsizetype last = tail.size() < 22 ? -1 : tail.lastIndexOf("PK\5\6", tail.size() - 22);
    qsizetype end = last;
    while (end > 0 && word(tail, end + 20) != tail.size() - end - 22)
        end = tail.lastIndexOf("PK\5\6", end - 1);
    if (end < 0 || word(tail, end + 20) != tail.size() - end - 22)
        end = last;
    if (end < 0)
        return {};
    if (!device->seek(dword(tail, end + 16)))
        return {};
    const QByteArray directory = device->read(qMin<qint64>(dword(tail, end + 12), 64 << 20));
    QList<ZipMember> members;
    for (qsizetype at = 0; at + 46 <= directory.size() && QByteArrayView(directory).sliced(at).startsWith("PK\1\2");) {
        const quint16 nameSize = word(directory, at + 28);
        members.append({QString::fromUtf8(directory.mid(at + 46, nameSize)), word(directory, at + 10),
                        dword(directory, at + 20), dword(directory, at + 42)});
        at += 46 + nameSize + word(directory, at + 30) + word(directory, at + 32);
    }
    return members;
}

// Larger than \p limit comes back just over it, never whole in memory. \p produced counts even discarded bytes.
QByteArray unzipped(QIODevice *device, const ZipMember &member, qint64 limit, qint64 *produced) {
    constexpr qint64 chunk = 256 * 1024;
    if (!device->seek(member.offset))
        return {};
    const QByteArray header = device->read(30);
    if (header.size() < 30 || !header.startsWith("PK\3\4"))
        return {};
    const qint64 start = qint64(member.offset) + 30 + qFromLittleEndian<quint16>(header.constData() + 26) +
                         qFromLittleEndian<quint16>(header.constData() + 28);
    if (!device->seek(start))
        return {};
    if (member.method == 0) {
        const QByteArray data = device->read(qMin<qint64>(member.compressedSize, limit + 1));
        *produced = data.size();
        return data;
    }
    z_stream stream{};
    if (member.method != Z_DEFLATED || inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return {};
    QByteArray data;
    QByteArray out(chunk, Qt::Uninitialized);
    qint64 left = member.compressedSize;
    int status = Z_OK;
    while (status == Z_OK && left > 0 && data.size() <= limit) {
        QByteArray in = device->read(qMin(left, chunk));
        if (in.isEmpty())
            break;
        left -= in.size();
        stream.next_in = reinterpret_cast<Bytef *>(in.data());
        stream.avail_in = uInt(in.size());
        do {
            stream.next_out = reinterpret_cast<Bytef *>(out.data());
            stream.avail_out = uInt(out.size());
            status = inflate(&stream, Z_NO_FLUSH);
            data.append(out.constData(), out.size() - stream.avail_out);
        } while (status == Z_OK && stream.avail_out == 0 && data.size() <= limit);
        // The last piece filled the buffer exactly.
        if (status == Z_BUF_ERROR)
            status = Z_OK;
    }
    inflateEnd(&stream);
    *produced = data.size();
    return status == Z_STREAM_END || data.size() > limit ? data : QByteArray();
}

class Reader {
  public:
    explicit Reader(const SongFinder &findSong, qint64 unzipLimit = qint64(4) << 30)
        : m_findSong(findSong), m_unzipLimit(unzipLimit) {}

    void readPath(const QString &path) {
        if (path.endsWith(".zip", Qt::CaseInsensitive)) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly))
                readZip(&file, 0);
            return;
        }
        QFile file(path);
        if (file.size() <= kMaxHistoryFile && file.open(QIODevice::ReadOnly))
            readFile(file.readAll());
    }

    // Apple keeps plays twice: daily per song with artist, and each play without. Daily rows count, timed by the other.
    QList<QJsonObject> listens() {
        if (m_dailyRows.isEmpty())
            return m_listens + m_eachPlay;
        for (QList<qint64> &starts : m_exactStarts)
            std::sort(starts.begin(), starts.end());
        QHash<QString, QSet<QString>> coveredDays;
        for (const DailyRow &row : std::as_const(m_dailyRows))
            coveredDays[dayKey(row.title, row.hours.first())].insert(row.artist.toLower());
        // The phone times them the same way, so one download gives the same listens on both.
        QHash<QString, QList<qint64>> taken;
        // Exact starts have no artist, so titles shared by two artists in an hour are skipped.
        QHash<QString, QSet<QString>> artistsInHour;
        for (const DailyRow &row : std::as_const(m_dailyRows)) {
            for (const qint64 hour : row.hours)
                artistsInHour[startKey(row.title, hour)].insert(row.artist.toLower());
        }
        for (const DailyRow &row : std::as_const(m_dailyRows)) {
            QList<qint64> found;
            for (const qint64 hour : row.hours) {
                if (artistsInHour.value(startKey(row.title, hour)).size() == 1)
                    found += m_exactStarts.value(startKey(row.title, hour));
            }
            std::sort(found.begin(), found.end());
            // Resuming after a pause logs another start.
            QList<qint64> starts;
            for (const qint64 start : std::as_const(found)) {
                if (starts.isEmpty() || start - starts.last() > samePlayMs)
                    starts.append(start);
            }
            const QString key = songKey(row.title, row.artist);
            const auto startOf = [&](int index) {
                QList<qint64> &times = taken[key];
                if (index < starts.size()) {
                    for (const qint64 hour : row.hours)
                        m_exactStarts[startKey(row.title, hour)].removeOne(starts.at(index));
                    times.append(starts.at(index));
                    return starts.at(index);
                }
                const qint64 apart = qMax(slotMs, row.plays > 0 ? row.ms / row.plays : row.ms);
                for (qint64 step = 0;; step += apart) {
                    for (const qint64 hour : row.hours) {
                        const qint64 start = hour + step;
                        if (std::none_of(times.cbegin(), times.cend(),
                                         [start, apart](qint64 time) { return qAbs(time - start) < apart; })) {
                            times.append(start);
                            return start;
                        }
                    }
                }
            };
            if (row.plays > 0) {
                for (int index = 0; index < row.plays; ++index)
                    addCounted(startOf(index), row.title, row.artist, {}, row.ms / row.plays);
            } else {
                QJsonObject skip = play(startOf(0), row.title, row.artist, {}, row.ms, 0);
                skip.insert("counted", false);
                m_listens.append(skip);
            }
        }
        for (const QJsonObject &listen : std::as_const(m_eachPlay)) {
            // The play-by-play artist may be the library's guess, so a title unique that day goes to its artist.
            const QSet<QString> artists =
                coveredDays.value(dayKey(listen.value("title").toString(), qint64(listen.value("at").toDouble())));
            if (artists.isEmpty() ||
                (artists.size() > 1 && !artists.contains(listen.value("artist").toString().toLower())))
                m_listens.append(listen);
        }
        return m_listens;
    }

    // Apple lists playlist songs by library id.
    QList<ImportedPlaylist> playlists() const {
        QList<ImportedPlaylist> playlists = m_playlists;
        for (const auto &[name, ids] : m_applePlaylists) {
            ImportedPlaylist playlist{name, {}, ids.size()};
            for (const qint64 id : ids) {
                if (m_appleTracks.contains(id))
                    playlist.songs.append(m_appleTracks.value(id));
            }
            playlists.append(playlist);
        }
        return playlists;
    }

  private:
    static QString startKey(const QString &title, qint64 hour) {
        return title.toLower() + ':' + QString::number(hour);
    }

    // UTC, as the daily file counts days.
    static QString dayKey(const QString &title, qint64 at) {
        return title.toLower() + ':' + QDateTime::fromMSecsSinceEpoch(at, QTimeZone::UTC).date().toString(Qt::ISODate);
    }

    void readZip(QIODevice *device, int depth) {
        for (const ZipMember &member : zipMembers(device)) {
            const QString path = member.path.toLower();
            // Nested at most two deep; the rest of a download, often gigabytes, is never unpacked.
            const bool innerZip = path.endsWith(".zip") && depth < 2;
            if (!innerZip && !isHistoryFile(path))
                continue;
            const qint64 limit = qMin(kMaxHistoryFile, m_unzipLimit - m_unzipped);
            qint64 produced = 0;
            QByteArray data = unzipped(device, member, limit, &produced);
            m_unzipped += produced;
            if (data.size() > limit)
                continue;
            if (innerZip) {
                QBuffer buffer(&data);
                if (buffer.open(QIODevice::ReadOnly))
                    readZip(&buffer, depth + 1);
            } else {
                readFile(data);
            }
        }
    }

    void readFile(const QByteArray &data) {
        const QString content = QString::fromUtf8(data.startsWith("\xEF\xBB\xBF") ? data.mid(3) : data);
        const QString trimmed = content.trimmed();
        if (!trimmed.startsWith('[') && !trimmed.startsWith('{')) {
            readCsv(csvRows(content));
            return;
        }
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(content.toUtf8(), &error);
        QList<QJsonObject> records;
        if (error.error == QJsonParseError::NoError) {
            if (document.isArray()) {
                for (const QJsonValue &value : document.array())
                    records.append(value.toObject());
            } else if (document.object().value("payload").toObject().contains("listens")) {
                for (const QJsonValue &value : document.object().value("payload").toObject().value("listens").toArray())
                    records.append(value.toObject());
            } else {
                records.append(document.object());
            }
        } else {
            // One record a line in some exports.
            for (const QString &line : content.split('\n', Qt::SkipEmptyParts))
                records.append(QJsonDocument::fromJson(line.toUtf8()).object());
        }
        for (const QJsonObject &record : std::as_const(records))
            addRecord(record);
    }

    void addRecord(const QJsonObject &record) {
        if (record.contains("playlists")) {
            addSpotifyPlaylists(record);
        } else if (record.contains("Track Identifier")) {
            const QString title = text(record, "Title");
            if (!title.isEmpty())
                m_appleTracks.insert(number(record, "Track Identifier"), {title, text(record, "Artist")});
        } else if (record.contains("Container Type")) {
            const QString name = text(record, "Title");
            QList<qint64> ids;
            for (const QJsonValue &id : record.value("Playlist Item Identifiers").toArray()) {
                // An id too large to convert is skipped.
                if (const qint64 number = id.toInteger(-1); number >= 0)
                    ids.append(number);
            }
            if (text(record, "Container Type") == "Playlist" && !name.isEmpty() && !ids.isEmpty())
                m_applePlaylists.append({name, ids});
        } else if (record.contains("ms_played")) {
            // One record a stream, timed at its end; podcasts have no track name.
            const QString title = text(record, "master_metadata_track_name");
            const QString artist = text(record, "master_metadata_album_artist_name");
            const qint64 ms = number(record, "ms_played");
            const qint64 end = parseTime(text(record, "ts"));
            if (!title.isEmpty() && !artist.isEmpty() && end > 0 && ms >= heardMs)
                m_listens.append(
                    play(end - ms, title, artist, text(record, "master_metadata_album_album_name"), ms, 0));
        } else if (record.contains("msPlayed")) {
            // Timed to the minute at its end.
            const QString title = text(record, "trackName");
            const QString artist = text(record, "artistName");
            const qint64 ms = number(record, "msPlayed");
            const qint64 end = parseTime(text(record, "endTime"));
            if (!title.isEmpty() && !artist.isEmpty() && end > 0 && ms >= heardMs)
                m_listens.append(play(end - ms, title, artist, {}, ms, 0));
        } else if (record.contains("track_metadata")) {
            addScrobble(record);
        } else if (record.contains("titleUrl") || record.contains("header")) {
            addWatched(record);
        }
    }

    void addSpotifyPlaylists(const QJsonObject &record) {
        for (const QJsonValue &value : record.value("playlists").toArray()) {
            const QJsonObject playlist = value.toObject();
            ImportedPlaylist found{text(playlist, "name"), {}};
            for (const QJsonValue &item : playlist.value("items").toArray()) {
                const QJsonObject track = item.toObject().value("track").toObject();
                if (!text(track, "trackName").isEmpty())
                    found.songs.append({text(track, "trackName"), text(track, "artistName")});
            }
            found.listed = found.songs.size();
            if (!found.name.isEmpty() && !found.songs.isEmpty())
                m_playlists.append(found);
        }
    }

    // Length is only known when the scrobbler sent it.
    void addScrobble(const QJsonObject &record) {
        const QJsonObject metadata = record.value("track_metadata").toObject();
        const QJsonObject info = metadata.value("additional_info").toObject();
        qint64 ms = number(info, "duration_played_ms");
        if (ms <= 0)
            ms = number(info, "duration_played") * 1000;
        if (ms <= 0)
            ms = number(info, "duration_ms");
        if (ms <= 0)
            ms = number(info, "duration") * 1000;
        const qint64 at = number(record, "listened_at") * 1000;
        if (at > 0)
            addCounted(at, text(metadata, "track_name"), text(metadata, "artist_name"), text(metadata, "release_name"),
                       ms);
    }

    // Music app plays by the artist's channel, without length.
    void addWatched(const QJsonObject &record) {
        if (!text(record, "header").contains("Music") && !text(record, "titleUrl").contains("music."))
            return;
        QString title = text(record, "title");
        if (title.startsWith("Watched "))
            title = title.mid(8).trimmed();
        const QJsonArray subtitles = record.value("subtitles").toArray();
        QString channel = subtitles.isEmpty() ? QString() : text(subtitles.at(0).toObject(), "name");
        if (channel.endsWith(" - Topic"))
            channel = channel.chopped(8).trimmed();
        const qint64 at = parseTime(text(record, "time"));
        if (at > 0)
            addCounted(at, title, channel, {}, 0);
    }

    void readCsv(const QList<QStringList> &rows) {
        if (rows.isEmpty())
            return;
        QStringList header;
        for (const QString &name : rows.first())
            header.append(name.trimmed());
        const auto column = [&](std::initializer_list<const char *> names) {
            for (const char *name : names) {
                if (header.contains(name))
                    return int(header.indexOf(name));
            }
            return -1;
        };
        const auto cell = [](const QStringList &row, int index) {
            return index >= 0 && index < row.size() ? row.at(index).trimmed() : QString();
        };
        const int played = column({"Play Duration Milliseconds"});

        // "Artist - Song", with the UTC hours of its plays.
        const int description = column({"Track Description"});
        if (description >= 0) {
            const int date = column({"Date Played"});
            const int count = column({"Play Count"});
            const int hours = column({"Hours"});
            // Downloads chosen together repeat shared days, so identical rows count once.
            QSet<QString> earlier;
            for (const DailyRow &row : std::as_const(m_dailyRows))
                earlier.insert(row.identity());
            for (const QStringList &row : rows.mid(1)) {
                const QString described = cell(row, description);
                const qsizetype dash = described.indexOf(" - ");
                const QDate day = QDate::fromString(cell(row, date), "yyyyMMdd");
                // Capped at once a minute, as a damaged count would take forever to time.
                const int plays = std::min(cell(row, count).toInt(), 24 * 60);
                const qint64 ms = cellNumber(cell(row, played));
                if (dash < 0 || !day.isValid() || (plays <= 0 && ms <= 0))
                    continue;
                QList<qint64> starts;
                for (const QString &hour : cell(row, hours).split(',', Qt::SkipEmptyParts)) {
                    bool ok = false;
                    const int value = hour.trimmed().toInt(&ok);
                    if (ok && value >= 0 && value <= 23)
                        starts.append(QDateTime(day, QTime(value, 0), QTimeZone::UTC).toMSecsSinceEpoch());
                }
                if (starts.isEmpty())
                    starts.append(QDateTime(day, QTime(12, 0), QTimeZone::UTC).toMSecsSinceEpoch());
                const DailyRow daily{described.mid(dash + 3).trimmed(), described.left(dash).trimmed(), starts, plays,
                                     ms};
                if (!earlier.contains(daily.identity()))
                    m_dailyRows.append(daily);
            }
            return;
        }

        const int title = column({"Song Name", "Content Name", "Title"});
        const int artist = column({"Artist Name", "Artist"});
        const int album = column({"Album Name", "Container Album Name"});
        const int start = column({"Event Start Timestamp", "Event Timestamp", "Event Received Timestamp"});
        const int length = column({"Media Duration In Milliseconds"});
        if (title < 0 || start < 0)
            return;
        for (const QStringList &row : rows.mid(1)) {
            const QString name = cell(row, title);
            const qint64 ms = cellNumber(cell(row, played));
            const qint64 at = parseTime(cell(row, start));
            if (name.isEmpty() || ms <= 0 || at <= 0)
                continue;
            m_exactStarts[startKey(name, at - at % hourMs)].append(at);
            // No artist here, so ask the library.
            const QString by =
                cell(row, artist).isEmpty() ? m_findSong(name, {}).value("artist").toString() : cell(row, artist);
            if (!by.isEmpty())
                m_eachPlay.append(play(at, name, by, cell(row, album), ms, cellNumber(cell(row, length))));
        }
    }

    QJsonObject entry(qint64 at, const QString &title, const QString &artist, const QString &album, qint64 ms,
                      const QVariantMap &song) {
        QJsonObject listen{{"at", at},
                           {"title", title},
                           {"artist", artist},
                           {"album", album.isEmpty() ? song.value("album").toString() : album},
                           {"genre", song.value("genre").toString()},
                           {"ms", ms}};
        if (!song.value("filePath").toString().isEmpty())
            listen.insert("path", song.value("filePath").toString());
        return listen;
    }

    // Counted by the same rule as playing here.
    QJsonObject play(qint64 at, const QString &title, const QString &artist, const QString &album, qint64 ms,
                     qint64 mediaMs) {
        const QVariantMap song = m_findSong(title, artist);
        QJsonObject listen = entry(at, title, artist, album, ms, song);
        const qint64 length = mediaMs > 0 ? mediaMs : qint64(song.value("durationSeconds").toDouble() * 1000);
        if (!countsAsPlay(ms, length))
            listen.insert("counted", false);
        return listen;
    }

    // Without a length, the library's stands in.
    void addCounted(qint64 at, const QString &title, const QString &artist, const QString &album, qint64 ms) {
        if (title.isEmpty() || artist.isEmpty())
            return;
        const QVariantMap song = m_findSong(title, artist);
        m_listens.append(entry(at, title, artist, album,
                               ms > 0 ? ms : qint64(song.value("durationSeconds").toDouble() * 1000), song));
    }

    SongFinder m_findSong;
    qint64 m_unzipped = 0;
    qint64 m_unzipLimit;
    QList<QJsonObject> m_listens;
    QList<DailyRow> m_dailyRows;
    QHash<QString, QList<qint64>> m_exactStarts;
    QList<QJsonObject> m_eachPlay;
    QList<ImportedPlaylist> m_playlists;
    QHash<qint64, std::pair<QString, QString>> m_appleTracks;
    QList<std::pair<QString, QList<qint64>>> m_applePlaylists;
};

} // namespace

QList<QJsonObject> readFiles(const QStringList &paths, const SongFinder &findSong, QList<ImportedPlaylist> *playlists) {
    Reader reader(findSong);
    for (const QString &path : paths)
        reader.readPath(path);
    if (playlists)
        *playlists = reader.playlists();
    return reader.listens();
}

namespace {
QStringList repeatKeys(const Listen &listen) {
    QStringList keys{songKey(listen.title, listen.artist)};
    if (!listen.path.isEmpty())
        keys.append("path:" + listen.path);
    return keys;
}
} // namespace

QList<QJsonObject> withoutImportedCopies(const QList<QJsonObject> &live, const QList<Listen> &existing) {
    QHash<QString, std::set<qint64>> imported;
    for (const Listen &listen : existing) {
        if (listen.imported && !listen.monthTotal) {
            for (const QString &key : repeatKeys(listen))
                imported[key].insert(listen.at);
        }
    }
    QList<QJsonObject> kept;
    for (const QJsonObject &entry : live) {
        const Listen listen(entry);
        const qint64 end = listen.at;
        const qint64 ms = qMax<qint64>(0, listen.ms);
        const qint64 from = end - ms + qMin(ms / 4, samePlayMs);
        const QStringList keys = repeatKeys(listen);
        const bool copied = !listen.monthTotal && std::any_of(keys.cbegin(), keys.cend(), [&](const QString &key) {
            const std::set<qint64> &times = imported[key];
            const auto found = times.lower_bound(from);
            return found != times.end() && *found <= end;
        });
        if (!copied)
            kept.append(entry);
    }
    return kept;
}

QList<QJsonObject> withoutRepeats(QList<QJsonObject> imported, const QList<Listen> &existing) {
    const auto msOf = [](const Listen &listen) { return qMax<qint64>(0, listen.ms); };
    const auto keys = repeatKeys;
    // -1 is one in the log.
    struct Seen {
        qint64 ms;
        bool counted;
        qsizetype added;
        qint64 start = 0;
    };
    QHash<QString, std::map<qint64, Seen>> seen;
    // Logged listens are timed at their end, imports at their start.
    QHash<QString, std::map<qint64, Seen>> loggedEnds;
    // Bounds how far past a time a covering listen can end.
    QHash<QString, qint64> longest;
    // Bounds how far apart two copies of a play can be.
    QHash<QString, qint64> longestSeen;
    const auto mark = [&](const Listen &listen, Seen entry) {
        for (const QString &key : keys(listen)) {
            seen[key][listen.at] = entry;
            longestSeen[key] = qMax(longestSeen.value(key), entry.ms);
        }
    };
    for (const Listen &listen : existing) {
        // A month's total covers no time.
        if (listen.monthTotal)
            continue;
        if (listen.imported)
            mark(listen, {msOf(listen), listen.counted, -1});
        // Imports end just before their length is up; logged plays, and older unmarked imports, end at their time.
        const qint64 start = listen.imported ? listen.at : listen.at - msOf(listen);
        const qint64 end = listen.imported ? listen.at + msOf(listen) - 1 : listen.at;
        for (const QString &key : keys(listen)) {
            loggedEnds[key][end] = {msOf(listen), listen.counted, -1, start};
            longest[key] = qMax(longest.value(key), msOf(listen));
        }
    }
    std::stable_sort(imported.begin(), imported.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value("at").toDouble() < b.value("at").toDouble();
    });
    QList<QJsonObject> added;
    for (const QJsonObject &entry : std::as_const(imported)) {
        const Listen listen(entry);
        const qint64 time = listen.at;
        const Seen *near = nullptr;
        const Seen *skip = nullptr;
        for (const QString &key : keys(listen)) {
            // Downloads time at the start, ListenBrainz part way: a play inside a logged listen is it, 1/4 or 75 s in.
            const std::map<qint64, Seen> &ends = loggedEnds[key];
            for (auto logged = ends.lower_bound(time);
                 logged != ends.end() && logged->first <= time + longest.value(key); ++logged) {
                const Seen &span = logged->second;
                // Exports time listens at their start, to the second.
                const bool exportedStart = time <= span.start && span.start - time < 1000;
                if ((exportedStart || time >= span.start + qMin(span.ms / 4, samePlayMs)) &&
                    (span.counted || !listen.counted)) {
                    near = &span;
                    break;
                }
            }
            if (near)
                break;
            // Less than half the earlier one apart is the same play, so a short song twice in a row is two.
            const std::map<qint64, Seen> &plays = seen[key];
            const qint64 reach = qMax(samePlayMs, qMax(longestSeen.value(key), msOf(listen)) / 2);
            for (auto play = plays.lower_bound(time - reach); play != plays.end() && play->first <= time + reach;
                 ++play) {
                const qint64 half = (play->first <= time ? play->second.ms : msOf(listen)) / 2;
                if (play->first != time && qAbs(time - play->first) >= half)
                    continue;
                // A skip only stands in until a play turns up.
                if (play->second.counted) {
                    near = &play->second;
                    break;
                }
                if (!skip)
                    skip = &play->second;
            }
            if (near)
                break;
        }
        if (!near)
            near = skip;
        if (!near) {
            mark(listen, {msOf(listen), listen.counted, added.size()});
            added.append(entry);
            continue;
        }
        // A skip and a play this close are one listen, a play.
        if (!listen.counted || near->counted)
            continue;
        if (near->added >= 0) {
            const Listen skip = added.at(near->added);
            const qsizetype index = near->added;
            added[index] = entry;
            mark(skip, {msOf(skip), true, index});
            mark(listen, {msOf(listen), true, index});
        } else {
            mark(listen, {msOf(listen), true, added.size()});
            added.append(entry);
        }
    }
    return added;
}

namespace {
// Just enough of a zip for the self-check: deflated files and a directory.
QByteArray zipOf(const QList<std::pair<QByteArray, QByteArray>> &files) {
    const auto add = [](QByteArray &to, quint32 value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            to.append(char((value >> (8 * i)) & 0xff));
    };
    QByteArray zip;
    QByteArray directory;
    for (const auto &[name, data] : files) {
        z_stream stream{};
        deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
        QByteArray packed(qsizetype(deflateBound(&stream, uLong(data.size()))), Qt::Uninitialized);
        stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
        stream.avail_in = uInt(data.size());
        stream.next_out = reinterpret_cast<Bytef *>(packed.data());
        stream.avail_out = uInt(packed.size());
        deflate(&stream, Z_FINISH);
        packed.resize(qsizetype(stream.total_out));
        deflateEnd(&stream);
        const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())));
        const quint32 offset = quint32(zip.size());
        for (QByteArray *header : {&zip, &directory}) {
            const bool central = header == &directory;
            add(*header, central ? 0x02014b50 : 0x04034b50, 4);
            if (central)
                add(*header, 20, 2);
            add(*header, 20, 2);
            add(*header, 0, 2);
            add(*header, Z_DEFLATED, 2);
            add(*header, 0, 4);
            add(*header, crc, 4);
            add(*header, quint32(packed.size()), 4);
            add(*header, quint32(data.size()), 4);
            add(*header, quint32(name.size()), 2);
            add(*header, 0, 2);
            if (central) {
                // Comment length, disk, internal and external attributes.
                add(*header, 0, 2);
                add(*header, 0, 2);
                add(*header, 0, 2);
                add(*header, 0, 4);
                add(*header, offset, 4);
            }
            *header += name;
        }
        zip += packed;
    }
    const quint32 directoryAt = quint32(zip.size());
    zip += directory;
    add(zip, 0x06054b50, 4);
    add(zip, 0, 4);
    add(zip, quint32(files.size()), 2);
    add(zip, quint32(files.size()), 2);
    add(zip, quint32(directory.size()), 4);
    add(zip, directoryAt, 4);
    add(zip, 0, 2);
    return zip;
}

class TestFiles {
  public:
    explicit TestFiles(SelfCheck &check) : m_check(check) {}

    QString write(const QString &name, const QByteArray &data) {
        QDir().mkpath(QFileInfo(m_dir.filePath(name)).path());
        QFile file(m_dir.filePath(name));
        m_check.expect(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "writes a test file");
        return file.fileName();
    }

    QString path(const QString &name) const {
        return m_dir.filePath(name);
    }

    static QVariantMap library(const QString &title, const QString &artist) {
        if (title.compare("Known", Qt::CaseInsensitive) == 0 && (artist.isEmpty() || artist == "Ann"))
            return {
                {"filePath", "C:/Music/known.flac"}, {"artist", "Ann"}, {"album", "First"}, {"durationSeconds", 200}};
        return {};
    }

  private:
    SelfCheck &m_check;
    QTemporaryDir m_dir;
};

QList<QJsonObject> checkSpotify(SelfCheck &check) {
    TestFiles files(check);
    const auto write = [&](const QString &name, const QByteArray &data) { return files.write(name, data); };
    const SongFinder library = &TestFiles::library;
    const QList<QJsonObject> spotify =
        readFiles({write("Streaming_History_Audio_2024.json",
                         R"([{"ts":"2024-03-01T10:03:20Z","ms_played":200000,"master_metadata_track_name":"Known",
                    "master_metadata_album_artist_name":"Ann","master_metadata_album_album_name":"First"},
                   {"ts":"2024-03-01T10:04:00Z","ms_played":20000,"master_metadata_track_name":"Other",
                    "master_metadata_album_artist_name":"Bo"},
                   {"ts":"2024-03-01T11:00:00Z","ms_played":900000,"episode_name":"A podcast"}])"),
                   write("StreamingHistory_music_0.json",
                         R"([{"endTime":"2024-03-02 09:00","artistName":"Bo","trackName":"Other","msPlayed":40000}])")},
                  library);
    check.expect(spotify.size() == 3, "reads Spotify's full and past-year histories, leaving podcasts out");
    check.expect(spotify.value(0).value("at").toDouble() ==
                     QDateTime(QDate(2024, 3, 1), QTime(10, 0), QTimeZone::UTC).toMSecsSinceEpoch(),
                 "times a stream from its start");
    check.expect(spotify.value(0).value("path") == "C:/Music/known.flac" &&
                     spotify.value(0).value("counted").isUndefined(),
                 "counts a stream of most of a library song towards it");
    check.expect(spotify.value(1).value("counted") == false, "counts a short stream of an unknown length as a skip");
    check.expect(spotify.value(2).value("counted").isUndefined(), "counts half a minute of an unknown length");

    const QList<QJsonObject> zero =
        readFiles({write("Streaming_History_Audio_2025.json",
                         R"([{"ts":"2025-01-01T10:00:00Z","ms_played":0,"master_metadata_track_name":"Known",
                    "master_metadata_album_artist_name":"Ann"}])")},
                  library);
    check.expect(zero.isEmpty(), "leaves out streams skipped at once");

    // 2:30 on a spring-forward night doesn't exist in local time.
    const QList<QJsonObject> utc =
        readFiles({write("StreamingHistory_music_1.json",
                         R"([{"endTime":"2024-03-31 02:30","artistName":"Bo","trackName":"Other","msPlayed":60000}])")},
                  library);
    check.expect(utc.value(0).value("at").toDouble() ==
                     QDateTime(QDate(2024, 3, 31), QTime(2, 29), QTimeZone::UTC).toMSecsSinceEpoch(),
                 "reads a time without a zone as UTC");
    return spotify;
}

void checkOtherServices(SelfCheck &check) {
    TestFiles files(check);
    const auto write = [&](const QString &name, const QByteArray &data) { return files.write(name, data); };
    const SongFinder library = &TestFiles::library;
    const QList<QJsonObject> others =
        readFiles({write("watch-history.json",
                         R"([{"header":"YouTube Music","title":"Watched Song","titleUrl":"https://music.youtube.com/x",
                    "subtitles":[{"name":"Cy - Topic"}],"time":"2024-04-01T08:00:00.000Z"},
                   {"header":"YouTube","title":"Watched A video","subtitles":[{"name":"Dee"}],
                    "time":"2024-04-01T09:00:00.000Z"}])"),
                   write("listens.jsonl",
                         R"({"listened_at":1712000000,"track_metadata":{"track_name":"Known","artist_name":"Ann"}})"
                         "\n"
                         R"({"listened_at":1712000500,"track_metadata":{"track_name":"Gone","artist_name":"Eve"}})")},
                  library);
    check.expect(others.size() == 3, "reads YouTube Music and ListenBrainz, leaving other videos out");
    check.expect(others.value(0).value("artist") == "Cy", "names a YouTube Music play by the artist's channel");
    check.expect(others.value(1).value("ms").toDouble() == 200000, "times a scrobble by the library's song");

    const QByteArray inner =
        zipOf({{"Spotify Extended Streaming History/Streaming_History_Audio_2023.json",
                R"([{"ts":"2023-01-01T10:00:00Z","ms_played":200000,"master_metadata_track_name":"Known",
                     "master_metadata_album_artist_name":"Ann"}])"},
               {"Spotify Extended Streaming History/Userdata.json", R"([{"ms_played":1}])"}});
    files.write("export.zip", zipOf({{"my_spotify_data.zip", inner}}));
    const QList<QJsonObject> zipped = readFiles({files.path("export.zip")}, library);
    check.expect(zipped.size() == 1, "reads only the history files in zips inside zips");

    // Other files don't use up the unpack allowance.
    files.write("large.zip", zipOf({{"Apple Media Services/Videos/clip.bin", QByteArray(1000, 'x')},
                                    {"Apple Media Services/Apple Music - Play History Daily Tracks.csv",
                                     "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                                     "\"Ann - Known\",20240312,9,200000,1\n"}}));
    Reader limited(library, 1024);
    limited.readPath(files.path("large.zip"));
    check.expect(limited.listens().size() == 1, "doesn't count files it never unpacks towards the limit");

    QByteArray lying =
        zipOf({{"Streaming_History_Audio_2023.json",
                QByteArray(8 << 20, ' ') +
                    R"([{"ts":"2023-01-01T10:00:00Z","ms_played":200000,"master_metadata_track_name":"Known",
                                        "master_metadata_album_artist_name":"Ann"}])"}});
    // The directory's declared size.
    lying.replace(lying.lastIndexOf("PK\1\2") + 24, 4, QByteArray(4, '\0'));
    const QString lyingPath = files.write("lying.zip", lying);
    Reader whole(library);
    whole.readPath(lyingPath);
    Reader capped(library, 1 << 20);
    capped.readPath(lyingPath);
    check.expect(whole.listens().size() == 1 && capped.listens().isEmpty(),
                 "stops unpacking at the limit, whatever size a zip claims");
    QByteArray cut = lying;
    cut.replace(lying.indexOf("PK\3\4") + 200, 2000, QByteArray(2000, '\xff'));
    Reader damaged(library);
    damaged.readPath(files.write("damaged.zip", cut));
    damaged.readPath(files.write("cut.zip", lying.left(lying.size() - 30)));
    check.expect(damaged.listens().isEmpty(), "leaves out damaged zips");
}

void checkApple(SelfCheck &check) {
    TestFiles files(check);
    const auto write = [&](const QString &name, const QByteArray &data) { return files.write(name, data); };
    const SongFinder library = &TestFiles::library;
    const QList<QJsonObject> apple =
        readFiles({write("Apple Music - Play History Daily Tracks.csv",
                         "Country,Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                         "IN,\"Ann - Known\",20240305,\"9, 10\",400000,2\n"),
                   write("Apple Music Play Activity.csv",
                         "Song Name,Event Start Timestamp,Play Duration Milliseconds,Media Duration In Milliseconds\n"
                         "Known,2024-03-05T09:10:00.000Z,200000,200000\n"
                         "Known,2024-03-05T09:11:00.000Z,5000,200000\n"
                         "Known,2024-03-05T10:20:00.000Z,200000,200000\n")},
                  library);
    check.expect(apple.size() == 2, "counts each of a day's plays once, though the other file has them too");
    check.expect(apple.value(0).value("at").toDouble() ==
                         QDateTime(QDate(2024, 3, 5), QTime(9, 10), QTimeZone::UTC).toMSecsSinceEpoch() &&
                     apple.value(1).value("at").toDouble() ==
                         QDateTime(QDate(2024, 3, 5), QTime(10, 20), QTimeZone::UTC).toMSecsSinceEpoch(),
                 "times a day's plays by the exact starts, in UTC, leaving out a resumed play");

    const QList<QJsonObject> spaced =
        readFiles({write("Apple Music - Play History Daily Tracks.csv",
                         "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                         "\"Ann - Known\",20240305,9,400000,2\n"),
                   write("Apple Music Play Activity.csv",
                         "Song Name,Event Start Timestamp,Play Duration Milliseconds,Media Duration In Milliseconds\n"
                         "Known,2024-03-05T09:00:00.000Z,200000,200000\n"
                         "Known,2024-03-06T08:00:00.000Z,200000,200000\n")},
                  library);
    check.expect(spaced.size() == 3, "keeps plays from days the daily file doesn't cover");
    check.expect(withoutRepeats(spaced, {}).size() == 3, "times a play without an exact start clear of the others");

    const QList<QJsonObject> spread =
        readFiles({write("Apple Music - Play History Daily Tracks.csv",
                         "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                         "\"Ann - Known\",20240310,\"9, 10\",450000,3\n")},
                  library);
    const auto hourOf = [&](int index) {
        return QDateTime::fromMSecsSinceEpoch(qint64(spread.value(index).value("at").toDouble()), QTimeZone::UTC)
            .time();
    };
    check.expect(spread.size() == 3 && hourOf(0) == QTime(9, 0) && hourOf(1) == QTime(10, 0) &&
                     hourOf(2) == QTime(9, 3),
                 "spreads plays without an exact start over the hours named");

    const QList<QJsonObject> longPlays =
        readFiles({write("Apple Music - Play History Daily Tracks.csv",
                         "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                         "\"Ann - Known\",20240311,9,960000,2\n")},
                  library);
    check.expect(longPlays.size() == 2 &&
                     longPlays.value(1).value("at").toDouble() - longPlays.value(0).value("at").toDouble() == 480'000 &&
                     withoutRepeats(longPlays, {}).size() == 2,
                 "spaces long plays without an exact start a whole play apart");

    const QByteArray daily = "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                             "\"Ann - Known\",20240307,9,200000,1\n";
    const QList<QJsonObject> twice = readFiles({write("Apple Music - Play History Daily Tracks.csv", daily),
                                                write("second/Apple Music - Play History Daily Tracks.csv", daily)},
                                               library);
    check.expect(twice.size() == 1, "counts a day two downloads share once");
    check.expect(readFiles({write("Apple Music - Play History Daily Tracks.csv",
                                  "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                                  "\"Ann - Known\",20240307,9,200000,2000000000\n")},
                           library)
                         .size() <= 24 * 60,
                 "limits a damaged play count");

    const QList<QJsonObject> sharedTitle =
        readFiles({write("Apple Music - Play History Daily Tracks.csv",
                         "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
                         "\"Ann - Intro\",20240308,9,60000,1\n\"Bo - Intro\",20240308,9,60000,1\n"),
                   write("Apple Music Play Activity.csv",
                         "Song Name,Event Start Timestamp,Play Duration Milliseconds,Media Duration In Milliseconds\n"
                         "Intro,2024-03-08T09:40:00.000Z,60000,60000\n")},
                  library);
    const qint64 nine = QDateTime(QDate(2024, 3, 8), QTime(9, 0), QTimeZone::UTC).toMSecsSinceEpoch();
    check.expect(sharedTitle.size() == 2 && sharedTitle.value(0).value("at").toDouble() == nine &&
                     sharedTitle.value(1).value("at").toDouble() == nine,
                 "gives no exact start to songs of two artists sharing a title in an hour");

    const QList<QJsonObject> byArtist = readFiles(
        {write("Apple Music - Play History Daily Tracks.csv",
               "Track Description,Date Played,Hours,Play Duration Milliseconds,Play Count\n"
               "\"Ann - Intro\",20240309,9,60000,1\n\"Bo - Intro\",20240309,9,60000,1\n"),
         write("Apple Music Play Activity.csv",
               "Song Name,Artist Name,Event Start Timestamp,Play Duration Milliseconds,Media Duration In Milliseconds\n"
               "Intro,Ann,2024-03-09T09:10:00.000Z,60000,60000\n"
               "Intro,Cy,2024-03-09T15:00:00.000Z,60000,60000\n")},
        library);
    check.expect(byArtist.size() == 3 && byArtist.value(2).value("artist") == "Cy",
                 "keeps another artist's play of a title the daily file covers");
}

void checkRepeats(SelfCheck &check, const QList<QJsonObject> &spotify) {
    QJsonObject repeat = spotify.value(0);
    repeat.insert("at", repeat.value("at").toDouble() + 60'000);
    QJsonObject importedEarlier = spotify.value(0);
    importedEarlier.insert("imported", true);
    const QList<QJsonObject> added = withoutRepeats({repeat, spotify.value(1)}, {importedEarlier});
    check.expect(added.size() == 1 && added.value(0).value("title") == "Other",
                 "skips a play of the same song within 75 seconds");

    QJsonObject skip = spotify.value(1);
    QJsonObject played = skip;
    played.remove("counted");
    played.insert("at", skip.value("at").toDouble() + 5'000);
    const QList<QJsonObject> kept = withoutRepeats({skip, played}, {});
    check.expect(kept.size() == 1 && kept.value(0).value("counted").isUndefined(),
                 "keeps the play when a skip of the same song comes just before it");
    QJsonObject credited = spotify.value(0);
    credited.insert("artist", "Ann & Bo");
    check.expect(withoutRepeats({credited}, {spotify.value(0)}).isEmpty(),
                 "knows a library song however its artists are credited");
    const qint64 ended = QDateTime(QDate(2024, 6, 1), QTime(12, 5), QTimeZone::UTC).toMSecsSinceEpoch();
    const QJsonObject logged{{"at", ended}, {"title", "Long"}, {"artist", "Ann"}, {"ms", 300'000}};
    const QJsonObject scrobbled{{"at", ended - 150'000}, {"title", "Long"}, {"artist", "Ann"}, {"ms", 300'000}};
    QJsonObject later = scrobbled;
    later.insert("at", ended + 300'000);
    const QList<QJsonObject> scrobbles = withoutRepeats({scrobbled, later}, {logged});
    check.expect(scrobbles.size() == 1 && scrobbles.value(0).value("at") == later.value("at"),
                 "knows a scrobble made part way through a listen already logged");
    QJsonObject total = logged;
    total.insert("plays", 40);
    total.insert("ms", 40 * 300'000);
    check.expect(withoutRepeats({scrobbled}, {total}).size() == 1, "doesn't take a month's total for a listen");
    QJsonObject importedBefore = logged;
    importedBefore.insert("imported", true);
    QJsonObject importedAgain = logged;
    importedAgain.insert("at", ended + 30'000);
    QJsonObject playedBefore = logged;
    playedBefore.insert("at", ended - 290'000);
    const QList<QJsonObject> again = withoutRepeats({playedBefore, importedAgain}, {importedBefore});
    check.expect(again.size() == 1 && again.value(0).value("at") == playedBefore.value("at"),
                 "takes an imported listen as starting at its time");
    const QJsonObject shortLogged{{"at", ended}, {"title", "Short"}, {"artist", "Ann"}, {"ms", 40'000}};
    QJsonObject replayed = shortLogged;
    replayed.insert("at", ended + 2'000);
    check.expect(withoutRepeats({replayed}, {shortLogged}).size() == 1,
                 "keeps a short song played again just after one logged");
    QJsonObject exported = logged;
    exported.insert("at", (ended - 300'000) / 1000 * 1000);
    exported.insert("imported", true);
    check.expect(withoutRepeats({exported}, {logged}).isEmpty(), "knows a listen read back from an export of it");
    QJsonObject justBefore = logged;
    justBefore.insert("at", ended - 290'000);
    check.expect(withoutRepeats({justBefore}, {logged}).size() == 1,
                 "keeps a play of the same song just before one logged");
    QJsonObject spotifyEarlier = logged;
    spotifyEarlier.insert("imported", true);
    spotifyEarlier.insert("at", ended - 300'000);
    check.expect(withoutRepeats({scrobbled}, {spotifyEarlier}).isEmpty(),
                 "knows a scrobble made part way through a play imported before");
    QJsonObject nextPlay = spotifyEarlier;
    nextPlay.remove("imported");
    nextPlay.insert("at", spotifyEarlier.value("at").toDouble() + 300'000);
    check.expect(withoutRepeats({nextPlay}, {spotifyEarlier}).size() == 1,
                 "keeps a play starting just as one imported before ends");
    const QJsonObject longLogged{{"at", ended + 600'000}, {"title", "Long"}, {"artist", "Ann"}, {"ms", 900'000}};
    QJsonObject inBoth = scrobbled;
    inBoth.insert("at", ended - 100'000);
    check.expect(withoutRepeats({inBoth}, {logged, longLogged}).isEmpty(), "finds a listen that overlaps another");
    const QJsonObject unknownLength{{"at", ended}, {"title", "Song"}, {"artist", "Eve"}, {"ms", 0}, {"imported", true}};
    QJsonObject sameAgain = unknownLength;
    sameAgain.remove("imported");
    check.expect(withoutRepeats({sameAgain}, {unknownLength}).isEmpty(),
                 "knows the same song at the same time however long it was");
    QJsonObject skipBefore = logged;
    skipBefore.insert("imported", true);
    skipBefore.insert("counted", false);
    QJsonObject playBefore = skipBefore;
    playBefore.remove("counted");
    playBefore.insert("at", ended + 10'000);
    QJsonObject playAgain = playBefore;
    playAgain.remove("imported");
    playAgain.insert("at", ended + 5'000);
    check.expect(withoutRepeats({playAgain}, {skipBefore, playBefore}).isEmpty(),
                 "takes a play already in the record over a skip next to it");
    QJsonObject downloadedAgain = logged;
    downloadedAgain.insert("at", ended + 120'000);
    check.expect(withoutRepeats({logged, downloadedAgain}, {}).size() == 1,
                 "knows a long play two downloads time minutes apart");
    QJsonObject scrobbleImported = scrobbled;
    scrobbleImported.insert("imported", true);
    check.expect(withoutImportedCopies({logged}, {scrobbleImported}).isEmpty() &&
                     withoutImportedCopies({shortLogged}, {scrobbleImported}).size() == 1,
                 "knows a play made elsewhere is here already as an import of its scrobble");
}

} // namespace

void checkPlaylists(SelfCheck &check) {
    TestFiles files(check);
    const auto write = [&](const QString &name, const QByteArray &data) { return files.write(name, data); };
    const QByteArray tracks = R"([{"Track Identifier": 1, "Title": "Get Lucky", "Artist": "Daft Punk"},
                                  {"Track Identifier": 2, "Title": "Instant Crush", "Artist": "Daft Punk"}])";
    const QByteArray applePlaylists =
        R"([{"Container Type": "Favorites Playlist", "Title": "Favorite Songs", "Playlist Item Identifiers": [1]},
            {"Container Type": "Playlist", "Title": "RAM", "Playlist Item Identifiers": [2, 1, 99, 1e100]}])";
    const QByteArray spotify = R"({"playlists": [{"name": "Road", "items": [
                                    {"track": {"trackName": "Get Lucky", "artistName": "Daft Punk"}},
                                    {"track": null, "episode": {"episodeName": "A podcast"}}]}]})";
    const auto expected = [](const QList<ImportedPlaylist> &found) {
        using Songs = QList<std::pair<QString, QString>>;
        return found.size() == 2 && found[0].name == "Road" && found[0].songs == Songs{{"Get Lucky", "Daft Punk"}} &&
               found[1].name == "RAM" &&
               found[1].songs == Songs{{"Instant Crush", "Daft Punk"}, {"Get Lucky", "Daft Punk"}} &&
               found[0].listed == 1 && found[1].listed == 3;
    };
    QList<ImportedPlaylist> chosen;
    const QList<QJsonObject> listens =
        readFiles({write("Apple Music Library Tracks.json", tracks),
                   write("Apple Music Library Playlists.json", applePlaylists), write("Playlist1.json", spotify)},
                  &TestFiles::library, &chosen);
    check.expect(expected(chosen) && listens.isEmpty(), "reads Spotify's and Apple Music's playlists");
    files.write("playlists.zip", zipOf({{"Spotify Account Data/Playlist1.json", spotify},
                                        {"Apple Media Services/Apple Music Library Tracks.json", tracks},
                                        {"Apple Media Services/Apple Music Library Playlists.json", applePlaylists}}));
    QList<ImportedPlaylist> zipped;
    readFiles({files.path("playlists.zip")}, &TestFiles::library, &zipped);
    check.expect(expected(zipped), "reads the playlists in a zip");
}

bool selfCheck() {
    SelfCheck check("Listening history import");
    checkPlaylists(check);
    const QList<QJsonObject> spotify = checkSpotify(check);
    checkOtherServices(check);
    checkApple(check);
    checkRepeats(check, spotify);
    return check.passed();
}

} // namespace listening_import
