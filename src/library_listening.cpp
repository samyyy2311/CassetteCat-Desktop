#include "library_controller.h"

#include "app_paths.h"
#include "self_check.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QSet>

#include <algorithm>

namespace {

int logYear(const QJsonObject &entry) {
    return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(entry.value("at").toDouble())).date().year();
}

QList<QJsonObject> readListeningLog(const QByteArray &log) {
    QList<QJsonObject> entries;
    for (const QByteArray &line : log.split('\n')) {
        const QJsonObject entry = QJsonDocument::fromJson(line).object();
        // A month's total from the phone may be untitled; any other entry needs a song.
        const bool named = !entry.value("path").toString().isEmpty() || !entry.value("title").toString().isEmpty() ||
                           entry.contains("plays");
        if (named && entry.value("at").toDouble() > 0)
            entries.append(entry);
    }
    return entries;
}

// A play counts once most of a song is heard; a skip only adds listening time. Listens logged before skips were
// kept are all plays, and a month's total from the phone carries its own plays.
int logPlays(const QJsonObject &entry) {
    return entry.value("counted").toBool(true) ? qMax(1, entry.value("plays").toInt(1)) : 0;
}

QVariantMap totalsFromLog(const QByteArray &log) {
    int plays = 0;
    qint64 listenedMs = 0;
    QSet<QString> songs;
    QVariantMap playsByPath;
    for (const QJsonObject &entry : readListeningLog(log)) {
        const int entryPlays = logPlays(entry);
        plays += entryPlays;
        listenedMs += static_cast<qint64>(entry.value("ms").toDouble());
        // An untitled total covers songs the phone no longer has; like the phone, it counts but isn't listed.
        if (entryPlays == 0 || entry.value("title").toString().isEmpty())
            continue;
        songs.insert(LibraryController::matchKey(entry.toVariantMap()));
        // A phone listen of a song this computer doesn't have counts without a file to list it under.
        const QString path = entry.value("path").toString();
        if (!path.isEmpty())
            playsByPath.insert(path, playsByPath.value(path).toInt() + entryPlays);
    }
    return {{"plays", plays}, {"listenedMs", listenedMs}, {"songCount", songs.size()}, {"playsByPath", playsByPath}};
}

// Plays and listening time per song, artist, album or genre, in the order each first appeared, so equal ranks keep
// that order.
class Tallies {
  public:
    void add(const QString &key, const QVariantMap &item, qint64 ms, int plays) {
        if (!m_tallies.contains(key)) {
            m_order.append(key);
            m_tallies.insert(key, Tally{item});
        }
        Tally &tally = m_tallies[key];
        tally.plays += plays;
        tally.listenedMs += ms;
    }

    // Only what was played counts as a song, artist, album or genre; skips add listening time.
    qsizetype playedCount() const {
        return std::count_if(m_tallies.cbegin(), m_tallies.cend(), [](const Tally &tally) { return tally.plays > 0; });
    }

    QVariantList ranked(int limit) const {
        QList<Tally> list;
        for (const QString &key : m_order) {
            if (m_tallies.value(key).plays > 0)
                list.append(m_tallies.value(key));
        }
        std::stable_sort(list.begin(), list.end(), [](const Tally &a, const Tally &b) {
            return a.plays != b.plays ? a.plays > b.plays : a.listenedMs > b.listenedMs;
        });
        QVariantList result;
        for (qsizetype i = 0; i < qMin<qsizetype>(limit, list.size()); ++i) {
            QVariantMap item = list[i].item;
            item.insert("plays", list[i].plays);
            item.insert("listenedMs", list[i].listenedMs);
            result.append(item);
        }
        return result;
    }

  private:
    struct Tally {
        QVariantMap item;
        int plays = 0;
        qint64 listenedMs = 0;
    };
    QHash<QString, Tally> m_tallies;
    QList<QString> m_order;
};

struct RecapTallies {
    Tallies songs, artists, albums, genres;

    void add(const QVariantMap &track, qint64 ms, int plays) {
        // Playing a song on both devices counts as one song.
        songs.add(LibraryController::matchKey(track), {{"track", track}}, ms, plays);
        for (const QString &artist : LibraryController::artistNames(track.value("artist").toString()))
            artists.add(artist.toLower(), {{"name", artist}, {"track", track}}, ms, plays);
        const QString album = track.value("album").toString().trimmed();
        if (!album.isEmpty())
            albums.add(album.toLower(), {{"name", album}, {"track", track}}, ms, plays);
        const QString genre = track.value("genre").toString().trimmed();
        if (!genre.isEmpty())
            genres.add(genre.toLower(), {{"name", genre}}, ms, plays);
    }
};

int busiestMonth(const QVariantList &months) {
    int busiest = -1;
    for (int i = 0; i < months.size(); ++i) {
        if (months[i].toDouble() > 0 && (busiest < 0 || months[i].toDouble() > months[busiest].toDouble()))
            busiest = i;
    }
    return busiest;
}

QVariantMap recapFromLog(const QByteArray &log, int year, int month) {
    RecapTallies tallies;
    QVariantList months(12, 0.0);
    int plays = 0;
    qint64 listenedMs = 0;
    qint64 firstListen = 0;
    for (const QJsonObject &entry : readListeningLog(log)) {
        if (logYear(entry) != year)
            continue;
        const qint64 at = static_cast<qint64>(entry.value("at").toDouble());
        const qint64 ms = static_cast<qint64>(entry.value("ms").toDouble());
        // The monthly totals always cover the whole year, so a month view can still offer the others.
        const int entryMonth = QDateTime::fromMSecsSinceEpoch(at).date().month() - 1;
        months[entryMonth] = months[entryMonth].toDouble() + ms;
        if (month >= 0 && entryMonth != month)
            continue;
        const QVariantMap track{{"filePath", entry.value("path").toString()},
                                {"title", entry.value("title").toString()},
                                {"artist", entry.value("artist").toString()},
                                {"album", entry.value("album").toString()},
                                {"genre", entry.value("genre").toString()}};
        // Listening time counts every minute. A month's total from the phone is dated the first of the month, so it
        // doesn't set when listening began.
        const int entryPlays = logPlays(entry);
        plays += entryPlays;
        listenedMs += ms;
        if (!entry.contains("plays"))
            firstListen = firstListen == 0 ? at : qMin(firstListen, at);
        // An untitled total covers songs the phone no longer has; like the phone, it counts but isn't listed.
        if (!track.value("title").toString().isEmpty())
            tallies.add(track, ms, entryPlays);
    }

    return {{"year", year},
            {"month", month},
            {"plays", plays},
            {"listenedMs", listenedMs},
            {"songCount", tallies.songs.playedCount()},
            {"artistCount", tallies.artists.playedCount()},
            {"firstListen", firstListen},
            {"topSongs", tallies.songs.ranked(10)},
            {"topArtists", tallies.artists.ranked(10)},
            {"topAlbums", tallies.albums.ranked(5)},
            {"topGenres", tallies.genres.ranked(3)},
            {"months", months},
            {"busiestMonth", busiestMonth(months)}};
}

} // namespace

namespace {
QByteArray listenLine(const QString &date, const QString &path, const QString &artist, qint64 ms) {
    QJsonObject entry{{"path", path}, {"title", path}, {"artist", artist}, {"album", "Album"}};
    entry.insert("at", QDateTime::fromString(date, Qt::ISODate).toMSecsSinceEpoch());
    entry.insert("genre", "Pop");
    entry.insert("ms", ms);
    return QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n';
}

QJsonObject phoneListen(const QString &title) {
    return QJsonObject{{"at", QDateTime::fromString("2026-04-01T12:00:00", Qt::ISODate).toMSecsSinceEpoch()},
                       {"title", title},
                       {"artist", "Dee"},
                       {"ms", 1000},
                       {"device", "phone"}};
}

QByteArray logLine(const QJsonObject &entry) {
    return QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n';
}
} // namespace

bool LibraryController::checkRecap() {
    SelfCheck check("Library listening recap");
    const QByteArray log = listenLine("2026-03-10T12:00:00", "a.flac", "Ann & Bo", 60000) +
                           listenLine("2026-03-11T12:00:00", "a.flac", "Ann & Bo", 30000) +
                           listenLine("2026-07-01T12:00:00", "b.flac", "Ann", 200000) +
                           listenLine("2025-12-31T12:00:00", "c.flac", "Cy", 90000) + "not json\n";
    const QVariantMap recap = recapFromLog(log, 2026, -1);
    const QVariantMap topArtist = recap.value("topArtists").toList().value(0).toMap();
    check.expect(recap.value("plays").toInt() == 3, "counts the year's plays");
    check.expect(recap.value("listenedMs").toLongLong() == 290000, "adds up the year's listening time");
    check.expect(recap.value("songCount").toInt() == 2, "counts the year's songs");
    check.expect(recap.value("artistCount").toInt() == 2, "counts each artist of a collaboration");
    check.expect(recap.value("topSongs").toList().value(0).toMap().value("track").toMap().value("filePath") == "a.flac",
                 "ranks the most played song first");
    check.expect(topArtist.value("name") == "Ann", "ranks the most played artist first");
    check.expect(topArtist.value("plays") == 3, "counts an artist's plays across collaborations");
    check.expect(recap.value("busiestMonth").toInt() == 6, "finds the busiest month");
    const QVariantMap march = recapFromLog(log, 2026, 2);
    check.expect(march.value("plays").toInt() == 2, "counts a month's plays");
    check.expect(march.value("listenedMs").toLongLong() == 90000, "adds up a month's listening time");
    check.expect(march.value("months").toList().value(6).toDouble() == 200000, "keeps every month's time");

    const QVariantMap phoneOnly = recapFromLog(
        logLine(phoneListen("Gone")) + logLine(phoneListen("Gone")) + logLine(phoneListen("Here")), 2026, -1);
    check.expect(phoneOnly.value("plays").toInt() == 3, "counts phone plays of songs not in the library");
    check.expect(phoneOnly.value("songCount").toInt() == 2, "counts phone songs not in the library");

    QJsonObject skip = phoneListen("Skipped");
    skip.insert("counted", false);
    const QVariantMap withSkip = recapFromLog(logLine(phoneListen("Here")) + logLine(skip), 2026, -1);
    check.expect(withSkip.value("plays").toInt() == 1, "doesn't count a skip as a play");
    check.expect(withSkip.value("songCount").toInt() == 1, "doesn't count a skipped song");
    check.expect(withSkip.value("listenedMs").toLongLong() == 2000, "adds a skip's time");
    check.expect(withSkip.value("topSongs").toList().size() == 1, "leaves a skipped song out of the top songs");

    QJsonObject total = phoneListen("Old");
    total.insert("plays", 4);
    total.insert("at", QDateTime::fromString("2026-01-01T00:00:00", Qt::ISODate).toMSecsSinceEpoch());
    const QVariantMap withTotal = recapFromLog(logLine(phoneListen("Here")) + logLine(total), 2026, -1);
    check.expect(withTotal.value("plays").toInt() == 5, "adds a month's total from the phone");
    check.expect(withTotal.value("songCount").toInt() == 2, "counts the song in a monthly total");
    check.expect(withTotal.value("firstListen").toLongLong() ==
                     QDateTime::fromString("2026-04-01T12:00:00", Qt::ISODate).toMSecsSinceEpoch(),
                 "doesn't date the first listen from a monthly total");
    total.insert("title", "");
    const QVariantMap withUntitled = recapFromLog(logLine(phoneListen("Here")) + logLine(total), 2026, -1);
    check.expect(withUntitled.value("plays").toInt() == 5, "adds an untitled monthly total");
    check.expect(withUntitled.value("songCount").toInt() == 1, "doesn't count an untitled total as a song");
    check.expect(withUntitled.value("topSongs").toList().size() == 1, "leaves an untitled total out of the top songs");

    QJsonObject desktopPlay = phoneListen("Here");
    desktopPlay.remove("device");
    desktopPlay.insert("path", "C:/Music/here.flac");
    const QVariantMap totals = totalsFromLog(logLine(phoneListen("Here")) + logLine(phoneListen("Gone")) +
                                             logLine(desktopPlay) + logLine(skip));
    check.expect(totals.value("plays").toInt() == 3, "counts plays from both devices");
    check.expect(totals.value("listenedMs").toLongLong() == 4000, "adds up time from both devices");
    check.expect(totals.value("songCount").toInt() == 2, "counts a song played on both devices once");
    check.expect(totals.value("playsByPath").toMap().value("C:/Music/here.flac").toInt() == 1,
                 "counts plays of each library file");
    return check.passed();
}

void LibraryController::recordListen(const QVariantMap &track, qint64 listenedMs, bool counted) {
    const QString path = track.value("filePath").toString();
    if (path.isEmpty() || listenedMs <= 0)
        return;
    QJsonObject entry{{"at", QDateTime::currentMSecsSinceEpoch()},
                      {"path", path},
                      {"title", track.value("title").toString()},
                      {"artist", track.value("artist").toString()},
                      {"album", track.value("album").toString()},
                      {"genre", track.value("genre").toString()},
                      {"ms", listenedMs}};
    if (!counted)
        entry.insert("counted", false);
    QFile file(listeningLogFilePath());
    if (!file.open(QIODevice::Append)) {
        qWarning() << "Could not record listen:" << file.errorString();
        return;
    }
    file.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n');
    file.close();
    emit listensChanged();
}

bool LibraryController::appendPhoneListens(const QList<QJsonObject> &listens) {
    QFile file(listeningLogFilePath());
    // A phone retries an upload whose answer it missed, and its full history includes this computer's own listens it
    // was sent, so any listen already in the log is not counted twice.
    const auto identity = [](const QJsonObject &listen) {
        return QString::number(static_cast<qint64>(listen.value("at").toDouble())) + QChar(0x1f) +
               listen.value("title").toString();
    };
    QSet<QString> recorded;
    if (file.open(QIODevice::ReadOnly)) {
        for (const QJsonObject &entry : readListeningLog(file.readAll()))
            recorded.insert(identity(entry));
        file.close();
    }
    if (!file.open(QIODevice::Append)) {
        qWarning() << "Could not record listens from the phone:" << file.errorString();
        return false;
    }
    bool added = false;
    for (QJsonObject listen : listens) {
        if (recorded.contains(identity(listen)))
            continue;
        added = true;
        listen.insert("device", "phone");
        const QByteArray line = QJsonDocument(listen).toJson(QJsonDocument::Compact) + '\n';
        if (file.write(line) != line.size()) {
            qWarning() << "Could not record listens from the phone:" << file.errorString();
            return false;
        }
        recorded.insert(identity(listen));
    }
    file.close();
    if (added)
        emit listensChanged();
    return true;
}

QJsonArray LibraryController::listensSince(qint64 since) const {
    QFile file(listeningLogFilePath());
    QJsonArray listens;
    if (!file.open(QIODevice::ReadOnly))
        return listens;
    for (const QJsonObject &entry : readListeningLog(file.readAll())) {
        if (entry.contains("device") || static_cast<qint64>(entry.value("at").toDouble()) <= since)
            continue;
        QJsonObject listen = entry;
        listen.remove("path");
        listens.append(listen);
    }
    return listens;
}

QVariantMap LibraryController::listeningTotals() const {
    QFile file(listeningLogFilePath());
    return totalsFromLog(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
}

QVariantList LibraryController::listeningYears() const {
    QFile file(listeningLogFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QList<int> years;
    for (const QJsonObject &entry : readListeningLog(file.readAll())) {
        if (!years.contains(logYear(entry)))
            years.append(logYear(entry));
    }
    std::sort(years.begin(), years.end(), std::greater<>());
    QVariantList result;
    for (int year : years)
        result.append(year);
    return result;
}

QVariantMap LibraryController::listeningRecap(int year, int month) const {
    QFile file(listeningLogFilePath());
    return recapFromLog(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(), year, month);
}

void LibraryController::clearListeningLog() {
    QFile::remove(listeningLogFilePath());
    emit listensChanged();
}
