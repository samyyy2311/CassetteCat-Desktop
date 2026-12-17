#include "library_controller.h"

#include "app_paths.h"
#include "listening_import.h"
#include "self_check.h"
#include "streaming.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QLocale>
#include <QMutex>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimeZone>

#include <algorithm>
#include <iterator>
#include <limits>
#include <map>

namespace {

// The local date and time of a moment. Converting to local time is slow, and a record converts every listen several
// times, so each day's offset from UTC is looked up once; a day the clocks change on is converted listen by listen.
// ponytail: the cache keeps the time zone the app started in; a zone changed while it runs shows from the next start.
QDateTime localTime(qint64 at) {
    constexpr qint64 day = 86'400'000;
    constexpr qint64 clocksChange = std::numeric_limits<qint64>::min();
    static thread_local QHash<qint64, qint64> offsets;
    const qint64 utcDay = at / day;
    auto offset = offsets.constFind(utcDay);
    if (offset == offsets.cend()) {
        const int first = QDateTime::fromMSecsSinceEpoch(utcDay * day).offsetFromUtc();
        const int last = QDateTime::fromMSecsSinceEpoch(utcDay * day + day - 1).offsetFromUtc();
        offset = offsets.insert(utcDay, first == last ? first * 1000LL : clocksChange);
    }
    return *offset == clocksChange ? QDateTime::fromMSecsSinceEpoch(at)
                                   : QDateTime::fromMSecsSinceEpoch(at + *offset, QTimeZone::UTC);
}

int logYear(const QJsonObject &entry) {
    return localTime(static_cast<qint64>(entry.value("at").toDouble())).date().year();
}

// Past the year 5138, or at or before 1970, the time is damaged and may not fit the date it's turned into.
bool hasPossibleTime(const QJsonObject &entry) {
    const double at = entry.value("at").toDouble();
    return at >= 1 && at < 1e14;
}

QList<QJsonObject> readListeningLog(const QByteArray &log) {
    QList<QJsonObject> entries;
    for (const QByteArray &line : log.split('\n')) {
        const QJsonObject entry = QJsonDocument::fromJson(line).object();
        // A month's total from the phone may be untitled; any other entry needs a song.
        const bool named = !entry.value("path").toString().isEmpty() || !entry.value("title").toString().isEmpty() ||
                           entry.contains("plays");
        if (named && hasPossibleTime(entry))
            entries.append(entry);
    }
    // Listens synced from the phone and imported history are logged after later ones.
    std::stable_sort(entries.begin(), entries.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value("at").toDouble() < b.value("at").toDouble();
    });
    return entries;
}

// Whether a file's last line was cut short, as by the app being killed while writing it.
bool endsMidLine(const QString &path) {
    QFile file(path);
    char last = '\n';
    return file.open(QIODevice::ReadOnly) && file.size() > 0 && file.seek(file.size() - 1) && file.getChar(&last) &&
           last != '\n';
}

// The listening log, read once and then kept in time order, so the record isn't read again after every song. Every
// change to the file goes through it, whether from the main thread or an import's.
class ListeningLog {
  public:
    // \p readOk, when given, says whether the log could be read: one that couldn't isn't an empty one.
    QList<QJsonObject> entries(bool *readOk = nullptr) {
        if (readOk)
            *readOk = true;
        while (true) {
            quint64 changes;
            QByteArray log;
            bool unread = false;
            {
                // Windows can't clear a log that's open, so it's read under the lock.
                QMutexLocker lock(&m_mutex);
                if (m_loaded)
                    return m_entries;
                changes = m_changes;
                QFile file(listeningLogFilePath());
                if (file.exists()) {
                    if (file.open(QIODevice::ReadOnly))
                        log = file.readAll();
                    unread = file.error() != QFileDevice::NoError;
                }
                if (unread)
                    qWarning() << "Could not read the listening log:" << file.errorString();
            }
            // Parsed without it, as a long log takes a while; a listen logged meanwhile reads it again.
            const QList<QJsonObject> read = readListeningLog(log);
            // A log that can't be read isn't taken for an empty one; it's read again next time.
            if (unread) {
                if (readOk)
                    *readOk = false;
                return read;
            }
            QMutexLocker lock(&m_mutex);
            if (m_loaded)
                return m_entries;
            if (changes == m_changes) {
                m_entries = read;
                m_loaded = true;
                return m_entries;
            }
        }
    }

    quint64 generation() {
        QMutexLocker lock(&m_mutex);
        return m_generation;
    }

    // Adds \p listens unless the log was cleared since \p generation. A write that fails part way is undone, as half
    // a line left behind would join the next listen logged and lose it.
    bool append(const QList<QJsonObject> &listens, quint64 generation) {
        QMutexLocker lock(&m_mutex);
        if (generation != m_generation)
            return true;
        QList<QJsonObject> added;
        std::copy_if(listens.cbegin(), listens.cend(), std::back_inserter(added), hasPossibleTime);
        QByteArray lines;
        for (const QJsonObject &listen : std::as_const(added))
            lines += QJsonDocument(listen).toJson(QJsonDocument::Compact) + '\n';
        if (lines.isEmpty())
            return true;
        // On a line of its own, or it would be lost with the broken one.
        if (endsMidLine(listeningLogFilePath()))
            lines.prepend('\n');
        QFile file(listeningLogFilePath());
        const bool opened = file.open(QIODevice::Append);
        const qint64 before = file.size();
        if (!opened || file.write(lines) != lines.size() || !file.flush()) {
            qWarning() << "Could not record listens:" << file.errorString();
            if (opened && !file.resize(before))
                qWarning() << "Could not undo a part-written listen:" << file.errorString();
            return false;
        }
        ++m_changes;
        if (m_loaded) {
            const auto earlier = [](const QJsonObject &a, const QJsonObject &b) {
                return a.value("at").toDouble() < b.value("at").toDouble();
            };
            std::stable_sort(added.begin(), added.end(), earlier);
            // A listen just ended goes after the rest; only a batch reaching back, such as an import, needs a merge.
            const qsizetype tail = m_entries.size();
            m_entries += added;
            if (tail > 0 && earlier(added.first(), m_entries.at(tail - 1)))
                std::inplace_merge(m_entries.begin(), m_entries.begin() + tail, m_entries.end(), earlier);
        }
        return true;
    }

    bool clear() {
        QMutexLocker lock(&m_mutex);
        QFile file(listeningLogFilePath());
        if (file.exists() && !file.remove()) {
            qWarning() << "Could not clear the listening log:" << file.errorString();
            return false;
        }
        ++m_generation;
        ++m_changes;
        m_entries.clear();
        m_loaded = true;
        return true;
    }

  private:
    QMutex m_mutex;
    QList<QJsonObject> m_entries;
    bool m_loaded = false;
    quint64 m_changes = 0;
    // Advanced by clearing the log, so an import started before doesn't bring its plays back.
    quint64 m_generation = 0;
};

ListeningLog &listeningLog() {
    static ListeningLog log;
    return log;
}

// A play counts once most of a song is heard; a skip only adds listening time. Listens logged before skips were
// kept are all plays, and a month's total from the phone carries its own plays.
int logPlays(const QJsonObject &entry) {
    return entry.value("counted").toBool(true) ? qMax(1, entry.value("plays").toInt(1)) : 0;
}

qint64 logAt(const QJsonObject &entry) {
    return static_cast<qint64>(entry.value("at").toDouble());
}

qint64 logMs(const QJsonObject &entry) {
    return static_cast<qint64>(entry.value("ms").toDouble());
}

int logMonth(const QJsonObject &entry) {
    return localTime(logAt(entry)).date().month() - 1;
}

// A month's total from the phone stands for plays from before single listens were kept. It is dated the first of its
// month and has no time of its own.
bool isMonthTotal(const QJsonObject &entry) {
    return entry.contains("plays");
}

QVariantMap logTrack(const QJsonObject &entry) {
    return {{"filePath", entry.value("path").toString()},
            {"title", entry.value("title").toString()},
            {"artist", entry.value("artist").toString()},
            {"album", entry.value("album").toString()},
            {"genre", entry.value("genre").toString()}};
}

// Services name the same genre differently, as "Hip-Hop/Rap", "Hip Hop" or "Rap", so those count as one.
QString genreKey(const QString &genre) {
    static const QHash<QString, QString> families{
        {"hiphop", "hiphoprap"}, {"rap", "hiphoprap"}, {"raphiphop", "hiphoprap"}, {"rb", "rbsoul"},
        {"rnb", "rbsoul"},       {"randb", "rbsoul"},  {"rnbsoul", "rbsoul"}};
    QString key;
    for (const QChar c : genre.toLower()) {
        if (c.isLetterOrNumber())
            key += c;
    }
    return families.value(key, key);
}

// Plays and listening time per song, artist, album or genre, in the order each first appeared, so equal ranks keep
// that order.
class Tallies {
  public:
    // The item is made only for a key not seen before; making one for every listen was most of a record's work.
    template <typename MakeItem>
    void add(const QString &key, MakeItem makeItem, qint64 ms, int plays, bool hasFile = false) {
        auto found = m_tallies.find(key);
        if (found == m_tallies.end()) {
            m_order.append(key);
            found = m_tallies.insert(key, Tally{makeItem(), hasFile});
        } else if (hasFile && !found->hasFile) {
            found->item = makeItem();
            found->hasFile = true;
        }
        Tally &tally = *found;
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
        bool hasFile = false;
        int plays = 0;
        qint64 listenedMs = 0;
    };
    QHash<QString, Tally> m_tallies;
    QList<QString> m_order;
};

struct RecapTallies {
    Tallies songs, artists, albums, genres;
    // As on the phone, songs and albums count only the library's songs; artists and genres count every listen.
    const QSet<QString> *library = nullptr;
    // A genre spelled several ways is named the way it was played most.
    QHash<QString, QHash<QString, int>> genreSpellings;

    void add(const QJsonObject &entry, qint64 ms, int plays) {
        const QString artistText = entry.value("artist").toString();
        const bool hasFile = !entry.value("path").toString().isEmpty();
        // Playing a song on both devices counts as one song.
        const QString songKey =
            LibraryController::matchKey({{"title", entry.value("title").toString()}, {"artist", artistText}});
        const bool inLibrary = !library || library->contains(songKey);
        if (inLibrary)
            songs.add(songKey, [&] { return QVariantMap{{"track", logTrack(entry)}}; }, ms, plays, hasFile);
        for (const QString &artist : LibraryController::artistNames(artistText))
            artists.add(
                artist.toLower(), [&] { return QVariantMap{{"name", artist}, {"track", logTrack(entry)}}; }, ms, plays,
                hasFile);
        const QString album = entry.value("album").toString().trimmed();
        if (inLibrary && !album.isEmpty())
            albums.add(
                album.toLower(), [&] { return QVariantMap{{"name", album}, {"track", logTrack(entry)}}; }, ms, plays,
                hasFile);
        const QString genre = entry.value("genre").toString().trimmed();
        if (!genre.isEmpty()) {
            const QString key = genreKey(genre);
            genres.add(key, [&] { return QVariantMap{{"key", key}}; }, ms, plays);
            genreSpellings[key][genre] += plays;
        }
    }

    QVariantList rankedGenres(int limit) const {
        QVariantList ranked = genres.ranked(limit);
        for (QVariant &value : ranked) {
            QVariantMap genre = value.toMap();
            const QHash<QString, int> spellings = genreSpellings.value(genre.take("key").toString());
            const auto most = std::max_element(spellings.keyValueBegin(), spellings.keyValueEnd(),
                                               [](const auto &a, const auto &b) { return a.second < b.second; });
            genre.insert("name", most->first);
            value = genre;
        }
        return ranked;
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

constexpr qint64 milestoneSteps[] = {100, 500, 1'000, 2'500, 5'000, 10'000, 25'000, 50'000, 100'000};
constexpr int artistMilestoneSteps[] = {100, 250, 500, 1'000, 2'500, 5'000};

// Each step of the ladder the listens reach, in minutes and in plays, dated by the listen that reached it. The log is
// taken in time order, so a month's total counts at the start of its month.
QVariantList milestonesReached(const QList<QJsonObject> &entries) {
    QVariantList reached;
    for (const bool minutes : {true, false}) {
        qint64 heard = 0;
        size_t next = 0;
        for (const QJsonObject &entry : entries) {
            if (next == std::size(milestoneSteps))
                break;
            heard += minutes ? logMs(entry) : logPlays(entry);
            while (next < std::size(milestoneSteps) && milestoneSteps[next] <= (minutes ? heard / 60'000 : heard)) {
                reached.append(QVariantMap{{"kind", minutes ? "minutes" : "plays"},
                                           {"threshold", milestoneSteps[next++]},
                                           {"at", logAt(entry)}});
            }
        }
    }
    return reached;
}

// The song listened to longest from one day to another, both included, among single listens.
QVariantMap topTrackBetween(const QList<QJsonObject> &entries, QDate first, QDate last) {
    QHash<QString, qint64> listened;
    QHash<QString, QJsonObject> withFile;
    QString top;
    QJsonObject topEntry;
    for (const QJsonObject &entry : entries) {
        const QDate day = localTime(logAt(entry)).date();
        if (isMonthTotal(entry) || entry.value("title").toString().isEmpty() || day < first || day > last)
            continue;
        const QString key = LibraryController::matchKey(
            {{"title", entry.value("title").toString()}, {"artist", entry.value("artist").toString()}});
        const qint64 ms = listened[key] += logMs(entry);
        if (!entry.value("path").toString().isEmpty() && !withFile.contains(key))
            withFile.insert(key, entry);
        if (top.isEmpty() || ms > listened.value(top)) {
            top = key;
            topEntry = entry;
        }
    }
    return top.isEmpty() ? QVariantMap() : logTrack(withFile.value(top, topEntry));
}

// The rankings and totals of a period's listens, with what its single listens show besides: the hours they fall in,
// the runs of days with music, the day with the most, and each artist's milestones.
QVariantMap periodRecord(const QList<QJsonObject> &entries, const QSet<QString> *library) {
    RecapTallies tallies;
    tallies.library = library;
    int plays = 0;
    qint64 listenedMs = 0;
    qint64 firstListen = 0;
    QList<qint64> hourly(24, 0);
    std::map<QDate, qint64> dailyMs;
    int daysListened = 0;
    int run = 0;
    int longestRun = 0;
    QDate runStart;
    QDate longestFrom;
    QDate longestTo;
    QDate lastDay;
    QHash<QString, int> artistPlays;
    QVariantList artistMilestones;
    for (const QJsonObject &entry : entries) {
        const int entryPlays = logPlays(entry);
        plays += entryPlays;
        listenedMs += logMs(entry);
        // An untitled total covers songs the phone no longer has; like the phone, it counts but isn't listed.
        if (!entry.value("title").toString().isEmpty())
            tallies.add(entry, logMs(entry), entryPlays);
        if (isMonthTotal(entry))
            continue;
        const QDateTime at = localTime(logAt(entry));
        if (firstListen == 0)
            firstListen = logAt(entry);
        hourly[at.time().hour()] += logMs(entry);
        dailyMs[at.date()] += logMs(entry);
        if (at.date() != lastDay) {
            run = lastDay.isValid() && lastDay.addDays(1) == at.date() ? run + 1 : 1;
            if (run == 1)
                runStart = at.date();
            if (run > longestRun) {
                longestRun = run;
                longestFrom = runStart;
                longestTo = at.date();
            }
            ++daysListened;
            lastDay = at.date();
        }
        const QString artists = entry.value("artist").toString();
        if (entryPlays == 0 || artists.trimmed().isEmpty())
            continue;
        for (const QString &artist : LibraryController::artistNames(artists)) {
            const int artistPlayCount = ++artistPlays[artist.toLower()];
            if (std::find(std::begin(artistMilestoneSteps), std::end(artistMilestoneSteps), artistPlayCount) !=
                std::end(artistMilestoneSteps)) {
                artistMilestones.append(QVariantMap{
                    {"kind", "plays"}, {"threshold", artistPlayCount}, {"at", logAt(entry)}, {"artist", artist}});
            }
        }
    }
    QVariantList hourlyMs;
    for (const qint64 ms : hourly)
        hourlyMs.append(ms);
    // A run of days goes on until a whole day passes without music.
    const bool running = lastDay.isValid() && lastDay >= QDate::currentDate().addDays(-1);
    // The first of the days with the most listening, with the song played longest on it, and on the longest run.
    const auto busiest = std::max_element(dailyMs.cbegin(), dailyMs.cend(),
                                          [](const auto &a, const auto &b) { return a.second < b.second; });
    const QVariantMap busiestDay =
        busiest == dailyMs.cend() ? QVariantMap()
                                  : QVariantMap{{"at", busiest->first.startOfDay().toMSecsSinceEpoch()},
                                                {"ms", busiest->second},
                                                {"track", topTrackBetween(entries, busiest->first, busiest->first)}};
    const QVariantMap longestRunDays = longestRun == 0
                                           ? QVariantMap()
                                           : QVariantMap{{"from", longestFrom.startOfDay().toMSecsSinceEpoch()},
                                                         {"to", longestTo.startOfDay().toMSecsSinceEpoch()},
                                                         {"track", topTrackBetween(entries, longestFrom, longestTo)}};
    return {{"plays", plays},
            {"listenedMs", listenedMs},
            {"songCount", tallies.songs.playedCount()},
            {"artistCount", tallies.artists.playedCount()},
            {"albumCount", tallies.albums.playedCount()},
            {"firstListen", firstListen},
            {"topSongs", tallies.songs.ranked(10)},
            {"topArtists", tallies.artists.ranked(10)},
            {"topAlbums", tallies.albums.ranked(10)},
            {"topGenres", tallies.rankedGenres(10)},
            {"hourlyMs", hourlyMs},
            {"daysListened", daysListened},
            {"longestStreak", longestRun},
            {"longestRun", longestRunDays},
            {"busiestDay", busiestDay},
            {"currentStreak", running ? run : 0},
            {"artistMilestones", artistMilestones}};
}

// Artists first played in the year, most played first. Anything logged before it, a month's total included, counts
// as heard before.
QVariantList newArtistsIn(const QList<QJsonObject> &entries, int year) {
    const qint64 start = QDate(year, 1, 1).startOfDay().toMSecsSinceEpoch();
    const qint64 end = QDate(year + 1, 1, 1).startOfDay().toMSecsSinceEpoch();
    QSet<QString> heardBefore;
    QHash<QString, QVariantMap> found;
    QStringList order;
    for (const QJsonObject &entry : entries) {
        if (logAt(entry) >= end)
            break;
        const QStringList artists = LibraryController::artistNames(entry.value("artist").toString());
        if (logAt(entry) < start) {
            for (const QString &artist : artists)
                heardBefore.insert(artist.toLower());
            continue;
        }
        if (isMonthTotal(entry) || logPlays(entry) == 0 || entry.value("artist").toString().trimmed().isEmpty())
            continue;
        for (const QString &artist : artists) {
            const QString key = artist.toLower();
            if (heardBefore.contains(key))
                continue;
            if (!found.contains(key)) {
                order.append(key);
                found.insert(key, {{"name", artist}, {"firstListen", logAt(entry)}, {"track", logTrack(entry)}});
            }
            found[key]["plays"] = found[key].value("plays").toInt() + 1;
        }
    }
    QVariantList result;
    for (const QString &key : order)
        result.append(found.value(key));
    std::stable_sort(result.begin(), result.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("plays").toInt() > b.toMap().value("plays").toInt();
    });
    return result;
}

template <typename Keep> QList<QJsonObject> entriesWhere(const QList<QJsonObject> &entries, Keep keep) {
    QList<QJsonObject> kept;
    std::copy_if(entries.cbegin(), entries.cend(), std::back_inserter(kept), keep);
    return kept;
}

// The listens the phone sent that the log doesn't hold yet, marked as the phone's. A phone retries an upload whose
// answer it missed, and its full history includes this computer's own listens it was sent, so one already in the log,
// the same song at the same time, isn't counted twice. Plays the phone imported may be ones imported here from another
// service, timed a little differently, and a play made on the phone may be here already as an import of its scrobble.
QList<QJsonObject> newPhoneListens(const QList<QJsonObject> &listens, const QList<QJsonObject> &logged) {
    const auto identity = [](const QJsonObject &listen) {
        return QString::number(logAt(listen)) + QChar(0x1f) + LibraryController::matchKey(listen.toVariantMap());
    };
    QSet<QString> recorded;
    for (const QJsonObject &entry : logged)
        recorded.insert(identity(entry));
    QList<QJsonObject> live;
    QList<QJsonObject> imported;
    for (QJsonObject listen : listens) {
        if (!hasPossibleTime(listen) || recorded.contains(identity(listen)))
            continue;
        listen.insert("device", "phone");
        recorded.insert(identity(listen));
        (listen.contains("imported") ? imported : live).append(listen);
    }
    return listening_import::withoutImportedCopies(live, logged) + listening_import::withoutRepeats(imported, logged);
}

// A listen logged here is timed when it ended, an imported one when it began; an export gives the start, in seconds.
qint64 startSeconds(const QJsonObject &entry) {
    return (entry.value("imported").toBool() ? logAt(entry) : logAt(entry) - logMs(entry)) / 1000;
}

// The single listens, oldest first. A month's total from before they were kept has no time of its own, so neither
// export format can hold it.
QList<QJsonObject> listensByStart(const QList<QJsonObject> &entries) {
    QList<QJsonObject> listens = entriesWhere(entries, [](const QJsonObject &entry) { return !isMonthTotal(entry); });
    std::stable_sort(listens.begin(), listens.end(),
                     [](const QJsonObject &a, const QJsonObject &b) { return startSeconds(a) < startSeconds(b); });
    return listens;
}

// Text from a song's tags: a spreadsheet would run one starting like a formula, so it's kept as text.
QString textCell(const QString &value) {
    static const QString formulaStarts = QStringLiteral("=+-@\t\r");
    return !value.isEmpty() && formulaStarts.contains(value.front()) ? '\'' + value : value;
}

QString csvCell(const QString &value) {
    const bool quoted = value.contains(',') || value.contains('"') || value.contains('\n') || value.contains('\r');
    return quoted ? '"' + QString(value).replace('"', "\"\"") + '"' : value;
}

// Every listen as a CSV row, for spreadsheets and other tools.
QByteArray listensCsv(const QList<QJsonObject> &entries) {
    QByteArray csv = "played_at,title,artist,album,duration_listened_ms,counted,imported\r\n";
    for (const QJsonObject &listen : listensByStart(entries)) {
        const QStringList cells{
            QDateTime::fromSecsSinceEpoch(startSeconds(listen), QTimeZone::UTC).toString(Qt::ISODate),
            textCell(listen.value("title").toString()),
            textCell(listen.value("artist").toString()),
            textCell(listen.value("album").toString()),
            QString::number(logMs(listen)),
            listen.value("counted").toBool(true) ? "true" : "false",
            listen.value("imported").toBool() ? "true" : "false"};
        QStringList row;
        for (const QString &cell : cells)
            row.append(csvCell(cell));
        csv += row.join(',').toUtf8() + "\r\n";
    }
    return csv;
}

// The plays in ListenBrainz's format, one a line, which ListenBrainz and this app can import. Skips aren't plays, and a
// play of a song with no artist is left out, as ListenBrainz takes none without one.
QByteArray listensJsonl(const QList<QJsonObject> &entries) {
    QByteArray jsonl;
    for (const QJsonObject &listen : listensByStart(entries)) {
        if (!listen.value("counted").toBool(true) || listen.value("artist").toString().trimmed().isEmpty())
            continue;
        QJsonObject metadata{{"artist_name", listen.value("artist").toString()},
                             {"track_name", listen.value("title").toString()},
                             {"additional_info", QJsonObject{{"duration_played_ms", logMs(listen)},
                                                             {"submission_client", "CassetteCat"}}}};
        if (!listen.value("album").toString().trimmed().isEmpty())
            metadata.insert("release_name", listen.value("album").toString());
        jsonl += QJsonDocument(QJsonObject{{"listened_at", startSeconds(listen)}, {"track_metadata", metadata}})
                     .toJson(QJsonDocument::Compact) +
                 '\n';
    }
    return jsonl;
}

// What the phone fetches: the listens made here after \p since, and with 0 also the plays imported here, which can be
// older than anything it has. "imports" changes whenever plays are imported, so the phone knows to fetch them.
QJsonObject phoneListens(const QList<QJsonObject> &entries, qint64 since) {
    QJsonArray listens;
    qint64 count = 0;
    qint64 times = 0;
    for (const QJsonObject &entry : entries) {
        if (entry.contains("device"))
            continue;
        const bool imported = entry.contains("imported");
        if (imported) {
            ++count;
            const QByteArray song =
                (entry.value("title").toString() + '\x1f' + entry.value("artist").toString()).toUtf8();
            times = (times + logAt(entry) + qint64(qChecksum(song)) * 65'537) % (qint64(1) << 31);
        }
        if (imported ? since != 0 : logAt(entry) <= since)
            continue;
        QJsonObject listen = entry;
        listen.remove("path");
        listens.append(listen);
    }
    // Which plays as well as how many, so importing others after clearing still reads as new; small enough to stay
    // exact as a JSON number.
    return {{"listens", listens}, {"imports", double(count * (qint64(1) << 31) + times)}};
}

// The latest single listens of a log in time order, newest first.
QVariantList recentIn(const QList<QJsonObject> &entries, int count) {
    QVariantList recent;
    for (auto entry = entries.crbegin(); entry != entries.crend() && recent.size() < count; ++entry) {
        if (!isMonthTotal(*entry) && !entry->value("title").toString().isEmpty())
            recent.append(QVariantMap{{"track", logTrack(*entry)}, {"at", logAt(*entry)}});
    }
    return recent;
}

// Whether \p entry is from this calendar date in an earlier year.
bool isOnThisDay(const QJsonObject &entry, const QDate &today) {
    if (isMonthTotal(entry) || logPlays(entry) <= 0)
        return false;
    const QDate day = localTime(logAt(entry)).date();
    return day.year() < today.year() && day.month() == today.month() && day.day() == today.day();
}

// The songs played on this calendar date in earlier years, most played first. A phone listen logged before the song
// was in the library has no path, so it counts for the library's song with the same title and artist.
QStringList playedOnThisDay(const QList<QJsonObject> &entries, qint64 now,
                            const QHash<QString, QString> &pathBySong = {}) {
    const QDate today = QDateTime::fromMSecsSinceEpoch(now).date();
    QHash<QString, int> plays;
    QStringList paths;
    for (const QJsonObject &entry : entries) {
        if (!isOnThisDay(entry, today))
            continue;
        QString path = entry.value("path").toString();
        if (path.isEmpty())
            path = pathBySong.value(LibraryController::matchKey(logTrack(entry)));
        if (path.isEmpty())
            continue;
        if (!plays.contains(path))
            paths.append(path);
        plays[path] += logPlays(entry);
    }
    std::stable_sort(paths.begin(), paths.end(),
                     [&](const QString &a, const QString &b) { return plays[a] > plays[b]; });
    return paths;
}

std::pair<QHash<QString, int>, QSet<QString>> playedAround(const QList<QJsonObject> &entries, const QString &seedKey,
                                                           qint64 now) {
    constexpr qint64 together = 30 * 60 * 1000;
    constexpr qint64 recently = 24 * 60 * 60 * 1000;
    QList<qint64> times;
    QStringList keys;
    QSet<QString> recent;
    for (const QJsonObject &entry : entries) {
        // Month totals have no time of their own, so they say nothing about what played together.
        if (isMonthTotal(entry) || entry.value("title").toString().isEmpty())
            continue;
        const QString key = LibraryController::matchKey(logTrack(entry));
        if (now - logAt(entry) < recently)
            recent.insert(key);
        if (logPlays(entry) > 0) {
            times.append(logAt(entry));
            keys.append(key);
        }
    }
    QHash<QString, int> near;
    for (qsizetype i = 0; i < keys.size(); ++i) {
        if (keys[i] != seedKey)
            continue;
        for (qsizetype j = i - 1; j >= 0 && times[i] - times[j] <= together; --j)
            ++near[keys[j]];
        for (qsizetype j = i + 1; j < keys.size() && times[j] - times[i] <= together; ++j)
            ++near[keys[j]];
    }
    near.remove(seedKey);
    return {near, recent};
}

// A year's listening time in each month, and the song played most in each, from that year's log.
std::pair<QVariantList, QVariantList> monthsOf(const QList<QJsonObject> &yearEntries, const QSet<QString> *library) {
    QVariantList months(12, 0.0);
    Tallies monthSongs[12];
    for (const QJsonObject &entry : yearEntries) {
        const int entryMonth = logMonth(entry);
        months[entryMonth] = months[entryMonth].toDouble() + logMs(entry);
        const QVariantMap track = logTrack(entry);
        const QString key = LibraryController::matchKey(track);
        if (!entry.value("title").toString().isEmpty() && (!library || library->contains(key))) {
            monthSongs[entryMonth].add(
                key, [&] { return QVariantMap{{"track", track}}; }, logMs(entry), logPlays(entry));
        }
    }
    QVariantList monthTopSongs;
    for (const Tallies &songs : monthSongs)
        monthTopSongs.append(songs.ranked(1).value(0));
    return {months, monthTopSongs};
}

// The whole record and one year of it, one month of that year, or the single listens from \p from up to \p to, from a
// log in time order.
QVariantMap listeningRecord(const QList<QJsonObject> &entries, int year, int month, qint64 from = 0, qint64 to = 0,
                            const QSet<QString> *library = nullptr) {
    QVariantMap totals = periodRecord(entries, library);
    QHash<QString, int> plays;
    QHash<QString, qint64> listened;
    // A bit for each month of a year with listens.
    std::map<int, int> listenedMonths;
    for (const QJsonObject &entry : entries) {
        listenedMonths[logYear(entry)] |= 1 << logMonth(entry);
        // A phone listen of a song this computer doesn't have counts without a file to list it under.
        const QString path = entry.value("path").toString();
        if (path.isEmpty())
            continue;
        if (logPlays(entry) > 0)
            plays[path] += logPlays(entry);
        listened[path] += logMs(entry);
    }
    QVariantMap playsByPath;
    QVariantMap msByPath;
    for (auto it = plays.cbegin(); it != plays.cend(); ++it)
        playsByPath.insert(it.key(), it.value());
    for (auto it = listened.cbegin(); it != listened.cend(); ++it)
        msByPath.insert(it.key(), it.value());
    QVariantList yearList;
    QVariantMap monthsByYear;
    for (auto year = listenedMonths.crbegin(); year != listenedMonths.crend(); ++year) {
        yearList.append(year->first);
        QVariantList months;
        for (int month = 0; month < 12; ++month) {
            if (year->second & (1 << month))
                months.append(month);
        }
        monthsByYear.insert(QString::number(year->first), months);
    }
    const QVariantList milestones = milestonesReached(entries) + totals.value("artistMilestones").toList();
    const QDate today = QDate::currentDate();
    const qint64 weekStart =
        today.addDays(-((today.dayOfWeek() - QLocale().firstDayOfWeek() + 7) % 7)).startOfDay().toMSecsSinceEpoch();
    totals.insert("playsByPath", playsByPath);
    totals.insert("msByPath", msByPath);
    // Each year's months with listens, so Rewind can offer them before working one out.
    totals.insert("monthsByYear", monthsByYear);
    totals.insert("recent", recentIn(entries, 5));
    totals.insert("milestones", milestones);
    totals.insert("weekStart", weekStart);
    totals.insert(
        "thisWeek",
        periodRecord(entriesWhere(entries, [&](const QJsonObject &e) { return logAt(e) >= weekStart; }), library)
            .value("topSongs")
            .toList()
            .mid(0, 5));
    // The whole record's months are the latest year's, as on the phone.
    if (!yearList.isEmpty()) {
        const int latest = yearList.first().toInt();
        const auto [months, monthTopSongs] =
            monthsOf(entriesWhere(entries, [latest](const QJsonObject &e) { return logYear(e) == latest; }), library);
        totals.insert("months", months);
        totals.insert("monthsYear", latest);
        totals.insert("monthTopSongs", monthTopSongs);
    }

    // Days can cross years, so they have no year's months, and a month's total has no day to fall on.
    if (to > from) {
        QVariantMap recap = periodRecord(entriesWhere(entries,
                                                      [from, to](const QJsonObject &e) {
                                                          return !isMonthTotal(e) && logAt(e) >= from && logAt(e) < to;
                                                      }),
                                         library);
        recap.insert("year", year);
        recap.insert("month", -1);
        recap.insert("from", from);
        recap.insert("to", to);
        return {{"totals", totals}, {"recap", recap}, {"years", yearList}};
    }

    const QList<QJsonObject> yearEntries =
        entriesWhere(entries, [year](const QJsonObject &e) { return logYear(e) == year; });
    const auto [months, monthTopSongs] = monthsOf(yearEntries, library);

    const QList<QJsonObject> periodEntries =
        month < 0 ? yearEntries
                  : entriesWhere(yearEntries, [month](const QJsonObject &e) { return logMonth(e) == month; });
    QVariantMap recap = periodRecord(periodEntries, library);
    recap.insert("year", year);
    recap.insert("month", month);
    recap.insert("from", 0);
    recap.insert("to", 0);
    // The monthly totals always cover the whole year, so a month view can still offer the others.
    recap.insert("months", months);
    recap.insert("busiestMonth", busiestMonth(months));
    recap.insert("monthTopSongs", monthTopSongs);
    if (month >= 0) {
        QVariantList reachedInMonth;
        for (const QVariant &milestone : milestones) {
            const QDate reached = localTime(milestone.toMap().value("at").toLongLong()).date();
            if (reached.year() == year && reached.month() - 1 == month)
                reachedInMonth.append(milestone);
        }
        recap.insert("milestones", reachedInMonth);
    } else {
        // Each year counts again from zero, so it has milestones of its own.
        recap.insert("milestones", milestonesReached(yearEntries) + recap.value("artistMilestones").toList());
        recap.insert("newArtists", newArtistsIn(entries, year));
        const QVariantMap lastYear = periodRecord(
            entriesWhere(entries, [year](const QJsonObject &e) { return logYear(e) == year - 1; }), library);
        if (lastYear.value("listenedMs").toLongLong() > 0)
            recap.insert("lastYear", lastYear);
    }
    return {{"totals", totals}, {"recap", recap}, {"years", yearList}};
}

QSet<QString> librarySongs(const QVariantList &library) {
    QSet<QString> songs;
    songs.reserve(library.size());
    for (const QVariant &track : library)
        songs.insert(LibraryController::matchKey(track.toMap()));
    return songs;
}

// A song first played on the phone is logged without a path, and keeps that first listen's track; once the library
// has the song, its rows and highlights play the library's file.
QVariantMap withLibraryTracks(QVariantMap recap, const QVariantList &library) {
    static const QStringList lists{"topSongs", "topArtists", "topAlbums"};
    static const QStringList highlights{"busiestDay", "longestRun"};
    const auto pathless = [](const QVariant &row) {
        const QVariantMap track = row.toMap().value("track").toMap();
        return !track.isEmpty() && track.value("filePath").toString().isEmpty();
    };
    QSet<QString> wanted;
    const auto want = [&](const QVariant &row) {
        if (pathless(row))
            wanted.insert(LibraryController::matchKey(row.toMap().value("track").toMap()));
    };
    for (const QString &list : lists)
        for (const QVariant &row : recap.value(list).toList())
            want(row);
    for (const QString &highlight : highlights)
        want(recap.value(highlight));
    if (wanted.isEmpty())
        return recap;
    QHash<QString, QVariantMap> found;
    for (const QVariant &value : library) {
        const QVariantMap track = value.toMap();
        const QString key = LibraryController::matchKey(track);
        if (wanted.contains(key) && !found.contains(key))
            found.insert(key, track);
    }
    const auto resolve = [&](QVariant &row) {
        if (!pathless(row))
            return;
        QVariantMap map = row.toMap();
        const auto library = found.constFind(LibraryController::matchKey(map.value("track").toMap()));
        if (library == found.cend())
            return;
        map.insert("track", *library);
        row = map;
    };
    for (const QString &list : lists) {
        QVariantList rows = recap.value(list).toList();
        for (QVariant &row : rows)
            resolve(row);
        recap.insert(list, rows);
    }
    for (const QString &highlight : highlights) {
        if (!recap.contains(highlight))
            continue;
        QVariant row = recap.value(highlight);
        resolve(row);
        recap.insert(highlight, row);
    }
    return recap;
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

bool checkCutLine() {
    QStandardPaths::setTestModeEnabled(true);
    ListeningLog log;
    QFile file(listeningLogFilePath());
    const bool cut = file.open(QIODevice::WriteOnly) && file.write(logLine(phoneListen("First")) + "{\"at\":17") > 0;
    file.close();
    const bool added = log.append({phoneListen("Second")}, log.generation());
    const QList<QJsonObject> entries = log.entries();
    log.clear();
    return cut && added && entries.size() == 2 && entries.last().value("title") == "Second";
}

bool checkPhoneListens() {
    SelfCheck check("Listening record sync");
    check.expect(checkCutLine(), "keeps a listen logged after one cut short");
    check.expect(readListeningLog("{\"at\":1e20,\"title\":\"A\"}\n{\"at\":5,\"title\":\"B\"}").size() == 1,
                 "leaves out a listen with an impossible time");
    const QJsonObject played{{"at", 1000}, {"path", "C:/Music/a.flac"}, {"title", "A"}, {"ms", 1000}};
    const QJsonObject fromPhone{{"at", 2000}, {"title", "B"}, {"ms", 1000}, {"device", "phone"}};
    QJsonObject imported{{"at", 500}, {"title", "C"}, {"ms", 1000}, {"imported", true}};
    const QJsonObject before = phoneListens({played, fromPhone}, 0);
    const QJsonObject all = phoneListens({imported, played, fromPhone}, 0);
    check.expect(all.value("listens").toArray().size() == 2 &&
                     all.value("listens").toArray().at(0).toObject().value("imported").toBool() &&
                     !all.value("listens").toArray().at(1).toObject().contains("path"),
                 "sends the whole record, imports included, without the phone's own or file paths");
    check.expect(phoneListens({imported, played}, 100).value("listens").toArray().size() == 1,
                 "sends only listens made here since the last sync");
    check.expect(all.value("imports") != before.value("imports"), "tells the phone when plays were imported");
    imported.insert("at", 600);
    check.expect(phoneListens({imported, played}, 0).value("imports") != all.value("imports"),
                 "tells the phone when other plays were imported");
    check.expect(newPhoneListens({QJsonObject{{"at", -1e16}, {"title", "A"}}, QJsonObject{{"at", 0}, {"title", "B"}},
                                  QJsonObject{{"at", 1e20}, {"title", "C"}}},
                                 {})
                     .isEmpty(),
                 "refuses listens from the phone with an impossible time");
    const QJsonObject intro{{"at", 3000}, {"title", "Intro"}, {"artist", "Ann"}, {"ms", 60000}, {"imported", true}};
    QJsonObject otherIntro = intro;
    otherIntro.insert("artist", "Bo");
    check.expect(newPhoneListens({intro, otherIntro}, {}).size() == 2,
                 "takes two songs from the phone sharing a title and a time");
    check.expect(newPhoneListens({intro}, {QJsonObject{{"at", 3000}, {"title", "intro"}, {"artist", "ann"}}}).isEmpty(),
                 "doesn't take a listen from the phone it has already");
    return check.passed();
}

QVariantMap recapFromLog(const QByteArray &log, int year, int month) {
    return listeningRecord(readListeningLog(log), year, month).value("recap").toMap();
}

QVariantMap totalsFromLog(const QByteArray &log) {
    return listeningRecord(readListeningLog(log), 2026, -1).value("totals").toMap();
}

qint64 msAt(const QString &date) {
    return QDateTime::fromString(date, Qt::ISODate).toMSecsSinceEpoch();
}

QVariantMap milestoneOf(const QVariantList &milestones, const QString &kind, qint64 threshold,
                        const QString &artist = {}) {
    for (const QVariant &value : milestones) {
        const QVariantMap milestone = value.toMap();
        if (milestone.value("kind") == kind && milestone.value("threshold").toLongLong() == threshold &&
            milestone.value("artist").toString() == artist)
            return milestone;
    }
    return {};
}

bool checkExport() {
    SelfCheck check("Listening record export");
    const QJsonObject logged{
        {"at", 1'700'000'200'000LL}, {"title", "Hey, \"You\""}, {"artist", "Someone"}, {"album", "A"}, {"ms", 200'000}};
    const QJsonObject imported{
        {"at", 1'600'000'000'000LL}, {"title", "Old"}, {"artist", "Someone"}, {"ms", 180'000}, {"imported", true}};
    QJsonObject skip = logged;
    skip.insert("at", 1'700'000'300'000LL);
    skip.insert("ms", 5'000);
    skip.insert("counted", false);
    QJsonObject monthTotal = logged;
    monthTotal.insert("plays", 4);
    const QList<QJsonObject> all{logged, imported, skip, monthTotal};

    const QList<QByteArray> csv = listensCsv(all).split('\n');
    check.expect(csv.value(0) == "played_at,title,artist,album,duration_listened_ms,counted,imported\r",
                 "starts the CSV with its header");
    check.expect(csv.value(1) == "2020-09-13T12:26:40Z,Old,Someone,,180000,true,true\r",
                 "gives an imported listen's start");
    check.expect(csv.value(2) == "2023-11-14T22:13:20Z,\"Hey, \"\"You\"\"\",Someone,A,200000,true,false\r",
                 "gives a listen's start and quotes a title with a comma and quotes");
    check.expect(csv.value(3).endsWith(",5000,false,false\r") && csv.size() == 5,
                 "keeps skips and leaves out monthly totals");
    QJsonObject formula = logged;
    formula.insert("title", "=1+1");
    formula.insert("artist", "@me");
    QJsonObject comma = logged;
    comma.insert("title", "-ish, ok");
    const QList<QByteArray> guarded = listensCsv({formula, comma}).split('\n');
    check.expect(guarded.value(1).startsWith("2023-11-14T22:13:20Z,'=1+1,'@me,A,") &&
                     guarded.value(2).startsWith("2023-11-14T22:13:20Z,\"'-ish, ok\",Someone,"),
                 "keeps a title or artist that starts like a formula as text");

    QJsonObject noArtist = logged;
    noArtist.insert("artist", "");
    check.expect(listensJsonl({noArtist}).isEmpty(), "leaves a play with no artist out of the ListenBrainz file");

    QTemporaryDir dir;
    QFile file(dir.filePath("listens.jsonl"));
    check.expect(file.open(QIODevice::WriteOnly) && file.write(listensJsonl(all)) > 0, "writes the ListenBrainz file");
    file.close();
    const QList<QJsonObject> back =
        listening_import::readFiles({file.fileName()}, [](const QString &, const QString &) { return QVariantMap(); });
    check.expect(back.size() == 2 && logAt(back.value(0)) == 1'600'000'000'000LL &&
                     logAt(back.value(1)) == 1'700'000'000'000LL && logMs(back.value(0)) == 180'000 &&
                     logMs(back.value(1)) == 200'000,
                 "reads its ListenBrainz plays back at the same times");
    return check.passed();
}

bool checkInsights() {
    SelfCheck check("Listening record insights");
    bool sameTimes = true;
    // Every 7 minutes for two years, so both of a year's clock changes, where there are any, are passed.
    for (qint64 at = msAt("2025-01-01T00:00:00"); at < msAt("2027-01-01T00:00:00"); at += 7 * 60'000 + 13'000) {
        const QDateTime local = QDateTime::fromMSecsSinceEpoch(at);
        sameTimes = sameTimes && localTime(at).date() == local.date() && localTime(at).time() == local.time();
    }
    check.expect(sameTimes, "finds each listen's local date and time");
    QByteArray log;
    for (int day = 0; day < 12; ++day) {
        log += logLine({{"at", msAt("2025-12-25T21:00:00") + day * 86'400'000LL},
                        {"title", "Song " + QString::number(day)},
                        {"artist", day == 11 ? "Eve" : "Dee"},
                        {"genre", day % 2 ? "Hip Hop" : "Hip-Hop/Rap"},
                        {"ms", 3 * 60'000}});
    }
    // A month's total from the phone is logged last but comes first in time.
    log += logLine(
        {{"at", msAt("2025-06-01T00:00:00")}, {"title", "Old"}, {"artist", "Dee"}, {"ms", 80 * 60'000}, {"plays", 90}});
    const QVariantMap totals = totalsFromLog(log);
    const QVariantList milestones = totals.value("milestones").toList();
    check.expect(milestoneOf(milestones, "minutes", 100).value("at").toLongLong() == msAt("2025-12-31T21:00:00"),
                 "dates a milestone by the listen that reached it, counting a month's total at its start");
    check.expect(milestoneOf(milestones, "plays", 100).value("at").toLongLong() == msAt("2026-01-03T21:00:00"),
                 "counts plays in a month's total towards the ladder");
    check.expect(milestoneOf(milestones, "plays", 500).isEmpty(), "leaves out steps not yet reached");
    check.expect(totals.value("longestStreak").toInt() == 12, "finds the longest run of days");
    check.expect(totals.value("hourlyMs").toList().value(21).toLongLong() == 36 * 60'000,
                 "adds up listening by hour without a month's total");
    check.expect(totals.value("topGenres").toList().size() == 1, "counts spellings of one genre as one");
    const QVariantMap year = recapFromLog(log, 2026, -1);
    check.expect(milestoneOf(year.value("milestones").toList(), "plays", 100).isEmpty(),
                 "counts a year's milestones from zero");
    check.expect(year.value("newArtists").toList().size() == 1 &&
                     year.value("newArtists").toList().value(0).toMap().value("name") == "Eve",
                 "finds the artists first played in a year");
    check.expect(year.value("lastYear").toMap().value("plays").toInt() == 97, "compares a year with the one before");
    check.expect(year.value("daysListened").toInt() == 5, "counts a year's days with music");

    const auto listen = [](const QString &date, const QString &title, int minutes) {
        return logLine({{"at", msAt(date)}, {"title", title}, {"artist", title}, {"ms", minutes * 60'000}});
    };
    const QVariantMap days =
        totalsFromLog(listen("2026-04-01T09:00:00", "Early", 6) + listen("2026-04-02T09:00:00", "Long", 10) +
                      listen("2026-04-02T10:00:00", "Early", 1) + listen("2026-04-03T09:00:00", "Early", 6) +
                      listen("2026-04-09T09:00:00", "Late", 20));
    const QVariantMap busiestDay = days.value("busiestDay").toMap();
    check.expect(busiestDay.value("at").toLongLong() == msAt("2026-04-09T00:00:00") &&
                     busiestDay.value("track").toMap().value("title") == "Late",
                 "finds the biggest day and the song played longest on it");
    const QVariantMap longestRun = days.value("longestRun").toMap();
    check.expect(longestRun.value("from").toLongLong() == msAt("2026-04-01T00:00:00") &&
                     longestRun.value("to").toLongLong() == msAt("2026-04-03T00:00:00") &&
                     longestRun.value("track").toMap().value("title") == "Early",
                 "finds the longest run's days and the song played longest over them");

    QByteArray artistLog;
    for (int i = 0; i < 100; ++i) {
        artistLog += logLine({{"at", msAt("2026-02-01T10:00:00") + i * 60'000LL},
                              {"title", "Hit"},
                              {"artist", "Ann & Bo"},
                              {"ms", 60'000}});
    }
    check.expect(milestoneOf(totalsFromLog(artistLog).value("milestones").toList(), "plays", 100, "Bo")
                         .value("at")
                         .toLongLong() == msAt("2026-02-01T11:39:00"),
                 "gives each artist of a collaboration their own milestones");
    check.expect(recapFromLog(artistLog, 2026, 1).value("milestones").toList().size() == 4 &&
                     recapFromLog(artistLog, 2026, 2).value("milestones").toList().isEmpty(),
                 "shows a month the milestones reached in it");

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QByteArray recent = logLine({{"at", now - 86'400'000}, {"title", "A"}, {"ms", 1000}}) +
                              logLine({{"at", now}, {"title", "B"}, {"ms", 1000}}) +
                              logLine({{"at", now - 1}, {"title", "B"}, {"ms", 1000}});
    const QVariantMap recentTotals = totalsFromLog(recent);
    check.expect(recentTotals.value("currentStreak").toInt() == 2, "keeps a run going through today");
    check.expect(recentTotals.value("thisWeek").toList().value(0).toMap().value("track").toMap().value("title") == "B",
                 "ranks this week's songs");
    return check.passed();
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
    const auto at = [](const char *date) { return QDateTime::fromString(date, Qt::ISODate).toMSecsSinceEpoch(); };
    QJsonObject monthTotal = phoneListen("Old");
    monthTotal.insert("plays", 4);
    monthTotal.insert("at", at("2026-03-01T00:00:00"));
    const QVariantMap days = listeningRecord(readListeningLog(log + logLine(monthTotal)), 2026, -1,
                                             at("2026-03-01T00:00:00"), at("2026-03-11T00:00:00"))
                                 .value("recap")
                                 .toMap();
    check.expect(days.value("plays").toInt() == 1 && days.value("listenedMs").toLongLong() == 60000,
                 "counts only the single listens on the days picked");
    const QVariantMap logTotals = totalsFromLog(log);
    check.expect(logTotals.value("msByPath").toMap().value("a.flac").toLongLong() == 90000,
                 "adds up each library file's listening time");
    check.expect(logTotals.value("monthsByYear").toMap().value("2026").toList() == QVariantList{2, 6},
                 "lists each year's months with listens");
    check.expect(logTotals.value("months").toList().value(6).toDouble() == 200000 &&
                     logTotals.value("months").toList().value(11).toDouble() == 0,
                 "gives the whole record the latest year's months");
    const QVariantList recent = logTotals.value("recent").toList();
    check.expect(recent.size() == 4 && recent.first().toMap().value("track").toMap().value("filePath") == "b.flac",
                 "lists the latest listens first");

    const QVariantMap phoneOnly = recapFromLog(
        logLine(phoneListen("Gone")) + logLine(phoneListen("Gone")) + logLine(phoneListen("Here")), 2026, -1);
    check.expect(phoneOnly.value("plays").toInt() == 3, "counts phone plays of songs not in the library");
    check.expect(phoneOnly.value("songCount").toInt() == 2, "counts phone songs not in the library");
    const QVariantList library{QVariantMap{{"filePath", "here.flac"}, {"title", "Here"}, {"artist", "Dee"}}};
    const QVariantMap added = withLibraryTracks(phoneOnly, library);
    QStringList addedPaths;
    for (const QVariant &row : added.value("topSongs").toList())
        addedPaths.append(row.toMap().value("track").toMap().value("filePath").toString());
    check.expect(addedPaths == QStringList{"", "here.flac"}, "plays a phone song from the library once it's added");
    const QSet<QString> songsHere = librarySongs(library);
    const QVariantMap counted =
        listeningRecord(readListeningLog(logLine(phoneListen("Gone")) + logLine(phoneListen("Here"))), 2026, -1, 0, 0,
                        &songsHere)
            .value("recap")
            .toMap();
    check.expect(counted.value("songCount").toInt() == 1 && counted.value("artistCount").toInt() == 1 &&
                     counted.value("plays").toInt() == 2,
                 "ranks only the library's songs, as the phone does, but every listen's artist and time");
    const QVariantMap hereOnly = withLibraryTracks(recapFromLog(logLine(phoneListen("Here")), 2026, -1), library);
    const auto pathOf = [](const QVariant &row) { return row.toMap().value("track").toMap().value("filePath"); };
    check.expect(pathOf(hereOnly.value("topArtists").toList().value(0)) == "here.flac" &&
                     pathOf(hereOnly.value("busiestDay")) == "here.flac",
                 "shows a phone song's library cover on artist rows and highlights");
    QJsonObject hereOnDesktop = phoneListen("Here");
    hereOnDesktop.remove("device");
    hereOnDesktop.insert("path", "here.flac");
    const QVariantMap bothDevices = recapFromLog(logLine(phoneListen("Here")) + logLine(hereOnDesktop), 2026, -1);
    check.expect(pathOf(bothDevices.value("topSongs").toList().value(0)) == "here.flac" &&
                     pathOf(bothDevices.value("topArtists").toList().value(0)) == "here.flac",
                 "shows the cover of a song first heard on the phone once it's played from a file here");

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
    const auto key = [](const char *path) { return matchKey({{"title", path}, {"artist", "Ann"}}); };
    auto around = listenLine("2026-03-10T11:40:00", "b.flac", "Ann", 1000);
    around += listenLine("2026-03-10T12:00:00", "s.flac", "Ann", 1000);
    around += listenLine("2026-03-10T12:40:00", "c.flac", "Ann", 1000);
    around += listenLine("2026-03-12T12:00:00", "s.flac", "Ann", 1000);
    around += listenLine("2026-03-12T12:10:00", "b.flac", "Ann", 1000);
    around += logLine(monthTotal);
    const auto aroundEntries = readListeningLog(around);
    const auto [playedNear, playedRecently] = playedAround(aroundEntries, key("s.flac"), at("2026-03-12T13:00:00"));
    check.expect(playedNear == QHash<QString, int>{{key("b.flac"), 2}},
                 "counts songs played within half an hour of the seed");
    check.expect(playedRecently == QSet<QString>{key("s.flac"), key("b.flac")},
                 "knows the songs played in the last day");
    check.expect(checkInsights(), "insights");
    check.expect(checkPhoneListens(), "sync");
    check.expect(checkExport(), "export");
    const QStringList onThisDay =
        playedOnThisDay(readListeningLog(listenLine("2025-03-10T09:00:00", "a.flac", "Ann", 60000) +
                                         listenLine("2024-03-10T20:00:00", "b.flac", "Bo", 60000) +
                                         listenLine("2023-03-10T08:00:00", "b.flac", "Bo", 60000) +
                                         listenLine("2026-03-10T08:00:00", "c.flac", "Cy", 60000) +
                                         listenLine("2025-03-11T08:00:00", "d.flac", "Di", 60000)),
                        at("2026-03-10T23:00:00"));
    check.expect(onThisDay == QStringList{"b.flac", "a.flac"},
                 "finds the songs played on this date in earlier years, most played first");
    const auto fromPhone = [](const QString &date) {
        return logLine({{"at", QDateTime::fromString(date, Qt::ISODate).toMSecsSinceEpoch()},
                        {"title", "a.flac"},
                        {"artist", "Ann"},
                        {"ms", 60000},
                        {"device", "phone"}});
    };
    const QStringList withPhone = playedOnThisDay(
        readListeningLog(listenLine("2025-03-10T09:00:00", "a.flac", "Ann", 60000) + fromPhone("2024-03-10T09:00:00") +
                         fromPhone("2023-03-10T09:00:00") + listenLine("2024-03-10T20:00:00", "b.flac", "Bo", 60000) +
                         listenLine("2023-03-10T08:00:00", "b.flac", "Bo", 60000)),
        at("2026-03-10T23:00:00"), {{LibraryController::matchKey({{"title", "a.flac"}, {"artist", "Ann"}}), "a.flac"}});
    check.expect(withPhone == QStringList{"a.flac", "b.flac"},
                 "counts a phone listen with no path for the library's song before ordering");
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
    if (listeningLog().append({entry}, listeningLog().generation()))
        emit listensChanged();
}

bool LibraryController::appendPhoneListens(const QList<QJsonObject> &listens) {
    bool readOk = false;
    const QList<QJsonObject> logged = listeningLog().entries(&readOk);
    // Without the log, nothing could be told apart from what it holds; the phone sends them again.
    if (!readOk)
        return false;
    const QList<QJsonObject> added = newPhoneListens(listens, logged);
    if (!listeningLog().append(added, listeningLog().generation()))
        return false;
    if (!added.isEmpty())
        emit listensChanged();
    return true;
}

QJsonObject LibraryController::listensForPhone(qint64 since) const {
    return phoneListens(listeningLog().entries(), since);
}

void LibraryController::loadListeningRecord(int year, int month, qint64 from, qint64 to) {
    // A record holding years of imported history takes a while to read and rank, and listens arrive meanwhile. One is
    // worked out at a time, so they don't slow each other down, and of those asked for meanwhile only the last follows.
    if (m_loadingRecord) {
        m_queuedRecord = {year, month, from, to};
        return;
    }
    m_loadingRecord = true;
    QThreadPool::globalInstance()->start([self = QPointer(this), year, month, from, to, library = m_tracks] {
        const QSet<QString> songs = librarySongs(library);
        QVariantMap record = listeningRecord(listeningLog().entries(), year, month, from, to, &songs);
        record.insert("totals", withLibraryTracks(record.value("totals").toMap(), library));
        record.insert("recap", withLibraryTracks(record.value("recap").toMap(), library));
        QMetaObject::invokeMethod(qApp, [self, record] {
            if (!self)
                return;
            self->m_loadingRecord = false;
            if (const auto queued = std::exchange(self->m_queuedRecord, std::nullopt))
                std::apply([&](auto... request) { self->loadListeningRecord(request...); }, *queued);
            else
                emit self->listeningRecordLoaded(record);
        });
    });
}

// Apart from loadListeningRecord, whose single answer the record's page is waiting for, but the same recap, so Home
// plays the same Rewind.
void LibraryController::loadRewindOffer(int year, int month) {
    const int request = ++m_rewindOfferRequest;
    QThreadPool::globalInstance()->start([self = QPointer(this), year, month, library = m_tracks, request] {
        const QSet<QString> songs = librarySongs(library);
        const QVariantMap record = listeningRecord(listeningLog().entries(), year, month, 0, 0, &songs);
        const QVariantMap recap = withLibraryTracks(record.value("recap").toMap(), library);
        QMetaObject::invokeMethod(qApp, [self, recap, request] {
            if (self && request == self->m_rewindOfferRequest)
                emit self->rewindOfferLoaded(recap);
        });
    });
}

std::pair<QHash<QString, int>, QSet<QString>> LibraryController::listeningAround(const QVariantMap &seed) {
    return playedAround(listeningLog().entries(), matchKey(seed), QDateTime::currentMSecsSinceEpoch());
}

void LibraryController::preloadListeningLog() {
    listeningLog().entries();
}

QVariantList LibraryController::recentListens(int count) const {
    return recentIn(listeningLog().entries(), count);
}

QStringList LibraryController::recentServerPaths(int count) const {
    const QList<QJsonObject> entries = listeningLog().entries();
    QStringList paths;
    for (auto entry = entries.crbegin(); entry != entries.crend() && paths.size() < count; ++entry) {
        const QString path = entry->value("path").toString();
        if (!isMonthTotal(*entry) && StreamingController::isRemotePath(path) && !paths.contains(path))
            paths.append(path);
    }
    return paths;
}

QVariantList LibraryController::onThisDay(qint64 now) const {
    const QList<QJsonObject> entries = listeningLog().entries();
    // Only a phone listen from this date with no path needs the library's songs by title and artist.
    const QDate today = QDateTime::fromMSecsSinceEpoch(now).date();
    QHash<QString, QString> pathBySong;
    if (std::any_of(entries.cbegin(), entries.cend(), [&](const QJsonObject &entry) {
            return entry.value("path").toString().isEmpty() && isOnThisDay(entry, today);
        })) {
        for (const QVariant &value : std::as_const(m_tracks)) {
            const QVariantMap track = value.toMap();
            pathBySong.insert(matchKey(track), track.value("filePath").toString());
        }
    }
    const QStringList paths = playedOnThisDay(entries, now, pathBySong);
    QVariantList songs;
    for (const QVariant &track : tracksForPaths(QVariantList(paths.cbegin(), paths.cend()))) {
        if (!track.toMap().isEmpty())
            songs.append(track);
        if (songs.size() == 20)
            break;
    }
    return songs;
}

void LibraryController::importListeningHistory(const QStringList &paths) {
    // One at a time: each leaves out what the log already holds, so two together would both add the same plays.
    if (m_importingHistory || paths.isEmpty())
        return;
    setImportingHistory(true);
    // A play from elsewhere counts towards the library song it was of: the same title and artist, or the same title
    // by the song's main artist, as other services often credit only the first. With no artist, a title only one song
    // has.
    QHash<QString, QVariantMap> byKey;
    QHash<QString, QVariantList> byMainArtist;
    QHash<QString, QVariantList> byTitle;
    for (const QVariant &value : std::as_const(m_tracks)) {
        const QVariantMap track = value.toMap();
        const QString title = track.value("title").toString();
        byKey.insert(matchKey(track), track);
        byMainArtist[matchKey({{"title", title}, {"artist", artistNames(track.value("artist").toString()).first()}})]
            .append(track);
        byTitle[title.trimmed().toLower()].append(track);
    }
    const listening_import::SongFinder findSong = [byKey, byMainArtist, byTitle](const QString &title,
                                                                                 const QString &artist) {
        const auto single = [](const QVariantList &tracks) {
            return tracks.size() == 1 ? tracks.first().toMap() : QVariantMap();
        };
        if (artist.trimmed().isEmpty())
            return single(byTitle.value(title.trimmed().toLower()));
        const QString key = matchKey({{"title", title}, {"artist", artist}});
        return byKey.contains(key) ? byKey.value(key) : single(byMainArtist.value(key));
    };
    QThreadPool::globalInstance()->start(
        [self = QPointer(this), paths, findSong, generation = listeningLog().generation()] {
            QList<listening_import::ImportedPlaylist> playlists;
            QList<QJsonObject> found = listening_import::readFiles(paths, findSong, &playlists);
            // Each playlist holds only the songs in the library, of all those the service listed.
            QVariantList offered;
            int listed = 0;
            for (const listening_import::ImportedPlaylist &playlist : std::as_const(playlists)) {
                QStringList trackPaths;
                for (const auto &[title, artist] : playlist.songs) {
                    const QString path = findSong(title, artist).value("filePath").toString();
                    if (!path.isEmpty())
                        trackPaths.append(path);
                }
                listed += int(playlist.listed);
                offered.append(QVariantMap{{"name", playlist.name}, {"trackPaths", trackPaths}});
            }
            for (QJsonObject &listen : found)
                listen.insert("imported", true);
            bool readOk = false;
            const QList<QJsonObject> logged = listeningLog().entries(&readOk);
            QList<QJsonObject> added = readOk ? listening_import::withoutRepeats(found, logged) : QList<QJsonObject>();
            added.removeIf([](const QJsonObject &listen) { return !hasPossibleTime(listen); });
            // Written here, as years of history take a while; clearing the log since drops them. A log that couldn't be
            // read fails the import rather than letting plays already in it in again.
            const bool saved = readOk && listeningLog().append(added, generation);
            const bool cleared = listeningLog().generation() != generation;
            QMetaObject::invokeMethod(
                qApp, [self, saved, cleared, added = int(added.size()), found = int(found.size()), offered, listed] {
                    if (self)
                        self->finishImport(cleared ? -2 : saved ? added : -1, found, offered, listed);
                });
        });
}

void LibraryController::finishImport(int added, int found, const QVariantList &playlists, int playlistSongs) {
    setImportingHistory(false);
    // Cleared while it ran: dropped on purpose, so there's nothing to report.
    if (added == -2)
        return;
    if (added > 0)
        emit listensChanged();
    emit listeningHistoryImported(added, found, playlists, playlistSongs);
}

bool LibraryController::exportListeningRecord(const QUrl &file, bool listenBrainz) const {
    bool readOk = false;
    const QList<QJsonObject> entries = listeningLog().entries(&readOk);
    const QByteArray data = listenBrainz ? listensJsonl(entries) : listensCsv(entries);
    QSaveFile output(file.toLocalFile());
    return readOk && output.open(QIODevice::WriteOnly) && output.write(data) == data.size() && output.commit();
}

void LibraryController::setImportingHistory(bool importing) {
    if (m_importingHistory == importing)
        return;
    m_importingHistory = importing;
    emit importingHistoryChanged();
}

bool LibraryController::clearListeningLog() {
    if (!listeningLog().clear())
        return false;
    emit listensChanged();
    return true;
}
