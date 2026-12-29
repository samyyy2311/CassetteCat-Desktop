#include "library_controller.h"

#include "app_paths.h"
#include "app_settings.h"
#include "audio_metadata.h"
#include "image_cache.h"
#include "library_scanner.h"
#include "listening_import.h"
#include "lyrics_store.h"
#include "self_check.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QImage>
#include <QFileInfo>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QPointer>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <climits>
#include <cmath>
#include <memory>
#include <numeric>
#include <utility>

namespace {

QString normalizedPath(QString path) {
    path = QDir::cleanPath(path.replace('\\', '/'));
#ifdef Q_OS_WIN
    path = path.toLower();
#endif
    return path;
}

QString customArtwork(const QString &filePath) {
    const QString custom = SettingsController::globalValue("artwork/custom/" + filePath).toString();
    const QString local = custom.startsWith("file:") ? QUrl(custom).toLocalFile() : custom;
    return !custom.isEmpty() && QFileInfo::exists(local) ? custom : QString();
}

// Trailing separator, so a sibling sharing the prefix doesn't match.
QString folderPrefix(const QString &folder) {
    QString prefix = normalizedPath(folder);
    if (!prefix.endsWith('/'))
        prefix += '/';
    return prefix;
}

QVariantList tracksInFolders(const QVariantList &tracks, const QStringList &folders) {
    QStringList prefixes;
    for (const QString &folder : folders)
        prefixes.append(folderPrefix(folder));
    QVariantList result;
    for (const QVariant &track : tracks) {
        const QString path = normalizedPath(track.toMap().value("filePath").toString());
        if (std::any_of(prefixes.cbegin(), prefixes.cend(), [&](const QString &p) { return path.startsWith(p); }))
            result.append(track);
    }
    return result;
}

// Entries may be file URLs or use other separators.
QString pathKey(QString path) {
    path = path.trimmed();
    if (path.isEmpty() || path.startsWith('#'))
        return {};
    if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
        path = QUrl(path).toLocalFile();
    return normalizedPath(path);
}

// Stored lowercased by QML's toggleFavorite(), or raw.
QString favoriteKey(const QString &path) {
    return pathKey(path).toLower();
}

// Same identity the QML queue uses.
QString trackIdentity(const QVariantMap &track) {
    QString title = track.value("title").toString();
    if (title.isEmpty())
        title = track.value("fileName").toString();
    title = title.trimmed().toLower();
    if (title.isEmpty())
        return track.value("filePath").toString();
    return title + QChar(0x1f) + track.value("artist").toString().trimmed().toLower() + QChar(0x1f) +
           track.value("album").toString().trimmed().toLower();
}

QStringList splitArtists(const QString &artist) {
    static const QRegularExpression separator(
        QStringLiteral("\\s*(?:[,&;/]|(?:\\b(?:feat|ft)\\b\\.?)|\\bfeaturing\\b)\\s*"),
        QRegularExpression::CaseInsensitiveOption);
    // Splitting is the slow part, and records split each listen several times.
    static thread_local QHash<QString, QStringList> splits;
    const auto known = splits.constFind(artist);
    if (known != splits.cend())
        return *known;
    const QString value = artist.trimmed();
    if (value.isEmpty())
        return {QStringLiteral("Unknown Artist")};
    const QStringList parts = value.split(separator, Qt::SkipEmptyParts);
    QStringList result;
    for (const QString &p : parts) {
        const QString trimmed = p.trimmed();
        if (!trimmed.isEmpty() && !result.contains(trimmed, Qt::CaseInsensitive))
            result.append(trimmed);
    }
    return splits.insert(artist, result.isEmpty() ? QStringList{value} : result).value();
}

QString sortKey(const QString &value) {
    static const QRegularExpression leadingArticle(QStringLiteral(R"(^\s*['"\[\({#._-]*(?:the|an|a)['"\]\)}#._-]*\s+)"),
                                                   QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression edgePunctuation(QStringLiteral(R"(^[\s'"\[\](){}#._-]+|[\s'"\[\](){}#._-]+$)"),
                                                    QRegularExpression::UseUnicodePropertiesOption);
    // Sorting compares names many times, so each key is made once.
    static thread_local QHash<QString, QString> keys;
    const auto known = keys.constFind(value);
    if (known != keys.cend())
        return *known;
    const QString lower = QString(value).remove(leadingArticle).remove(edgePunctuation).toLower();
    return keys.insert(value, lower.isEmpty() ? value.toLower() : lower).value();
}

int symbolOrNumberCategory(const QString &key) {
    if (key.isEmpty())
        return 0;
    return key.at(0).isLetter() ? 1 : 0;
}

int compareSortKeys(const QString &left, const QString &right) {
    const QString keyA = sortKey(left);
    const QString keyB = sortKey(right);
    const int catA = symbolOrNumberCategory(keyA);
    const int catB = symbolOrNumberCategory(keyB);
    if (catA != catB)
        return catA - catB;
    return QString::localeAwareCompare(keyA, keyB);
}

// Apostrophes are dropped so "don't" matches "dont".
QString foldedForSearch(const QString &text) {
    const QString decomposed = text.normalized(QString::NormalizationForm_KD).toCaseFolded();
    QString folded;
    folded.reserve(decomposed.size());
    for (const char32_t c : decomposed.toUcs4()) {
        if (QChar::isLetterOrNumber(c))
            folded += QChar::fromUcs4(c);
        else if (QChar::isMark(c) || c == U'\'' || c == 0x2019)
            continue;
        else if (!folded.isEmpty() && !folded.endsWith(' '))
            folded += ' ';
    }
    return folded.trimmed();
}

QStringList sungLines(const QString &text) {
    static const QRegularExpression tags(QStringLiteral(R"(\[[^\]]*\]|<[^>]*>)"));
    QStringList lines;
    for (const QString &raw : text.split('\n')) {
        const QString line = QString(raw).remove(tags).trimmed();
        if (!line.isEmpty() && !lines.contains(line))
            lines.append(line);
    }
    return lines;
}

} // namespace

LibraryController::LibraryController(QObject *parent)
    : QAbstractListModel(parent), m_folderWatcher(this), m_watchDebounce(this), m_scanProcess(this) {
    m_watchDebounce.setSingleShot(true);
    m_watchDebounce.setInterval(750);
    connect(this, &LibraryController::tracksChanged, this, [this] {
        m_catalogGroups.clear();
        m_albumKeys.clear();
        m_songTitlesByArtist.clear();
        m_foldedTexts.clear();
        m_lyricsRead = false;
        ++m_lyricsRevision;
        emit lyricsChanged();
    });
    // Edits come in batches.
    m_cacheSave.setSingleShot(true);
    m_cacheSave.setInterval(2000);
    connect(&m_cacheSave, &QTimer::timeout, this, &LibraryController::saveLibraryCache);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        if (m_cacheSave.isActive())
            saveLibraryCache();
    });
    connect(&m_folderWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
        if (!m_autoScan)
            return;
        const QString changed = folderPrefix(path);
        for (const QString &folder : std::as_const(m_folders)) {
            if (changed.startsWith(folderPrefix(folder)))
                m_changedFolders.insert(folder);
        }
        m_watchDebounce.start();
    });
    connect(&m_watchDebounce, &QTimer::timeout, this, &LibraryController::rescanChangedFolders);
    m_scanStalled.setSingleShot(true);
    m_scanStalled.setInterval(2 * 60 * 1000);
    connect(&m_scanStalled, &QTimer::timeout, this, [this] {
        qWarning().noquote() << "SCAN_STALLED:" << m_activeScanPath << m_fileBeingScanned;
        // A merely slow file isn't skipped next scan.
        m_fileBeingScanned.clear();
        m_scanProcess.kill();
    });
    connect(&m_scanProcess, &QProcess::readyReadStandardError, this, [this] {
        m_scanStalled.start();
        while (m_scanProcess.canReadLine()) {
            const QByteArray line = m_scanProcess.readLine();
            if (line.startsWith(kScanReading))
                m_fileBeingScanned = QString::fromUtf8(line.mid(qstrlen(kScanReading)).trimmed());
        }
    });
    connect(&m_scanProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        // The only failure finished() doesn't follow.
        if (error != QProcess::FailedToStart)
            return;
        qWarning().noquote() << "SCAN_NOT_STARTED:" << m_scanProcess.errorString();
        m_scanStalled.stop();
        m_pendingScanPaths.clear();
        finishScan();
    });
    connect(&m_scanProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        m_scanStalled.stop();
        const bool current = m_activeScanGeneration == m_scanGeneration;
        if (current) {
            const QJsonDocument document = QJsonDocument::fromJson(m_scanProcess.readAllStandardOutput());
            if (exitStatus == QProcess::NormalExit && exitCode == 0 && document.isArray()) {
                m_scannedTracks.insert(m_activeScanPath, document.toVariant().toList());
            } else if (exitStatus == QProcess::CrashExit && !m_fileBeingScanned.isEmpty() &&
                       !m_crashingFiles.contains(m_fileBeingScanned) && m_crashingFiles.size() < 10) {
                // One damaged file mustn't keep its folder out.
                qWarning().noquote() << "SCAN_CRASHED:" << m_fileBeingScanned;
                m_crashingFiles.append(m_fileBeingScanned);
                m_pendingScanPaths.prepend(m_activeScanPath);
            }
        }
        if (!m_pendingScanPaths.isEmpty())
            startScan();
        else if (current)
            finishScan();
    });

    QStringList savedFolders = SettingsController::globalValue("library/folders").toStringList();
    if (savedFolders.isEmpty())
        savedFolders = {SettingsController::globalValue("library/folder").toString()};
    savedFolders.removeAll(QString());
    m_folders = savedFolders;
    m_autoScan = SettingsController::globalValue("library/autoScan", true).toBool();

    loadLibraryCache();

    if (!savedFolders.isEmpty()) {
        // Read ahead, so the first play doesn't wait for years of listens.
        QThreadPool::globalInstance()->start([] { preloadListeningLog(); });
        if (m_autoScan)
            QTimer::singleShot(100, this, [this] { setFolderPaths(m_folders); });
    }
}

void LibraryController::finishScan() {
    QHash<QString, QVariant> scanned;
    for (const QVariantList &found : std::as_const(m_scannedTracks)) {
        for (const QVariant &track : found)
            scanned.insert(track.toMap().value("filePath").toString(), track);
    }
    QSet<QString> seenPaths;
    QVariantList tracks;
    for (const QString &folder : std::as_const(m_folders)) {
        // Unchanged or unreadable folders, like an unplugged drive, keep their songs.
        const QVariantList found =
            m_scannedTracks.contains(folder) ? m_scannedTracks.value(folder) : tracksInFolders(m_tracks, {folder});
        for (const QVariant &value : found) {
            QVariantMap track = value.toMap();
            const QString path = track.value("filePath").toString();
            if (path.isEmpty() || seenPaths.contains(path))
                continue;
            seenPaths.insert(path);
            // A nested folder may keep songs the outer scan just reread.
            track = m_changedDuringScan.value(path, scanned.value(path, track)).toMap();
            const QString custom = customArtwork(path);
            if (!custom.isEmpty())
                track.insert("artworkUrl", custom);
            tracks.append(track);
        }
    }
    m_scannedTracks.clear();
    m_changedDuringScan.clear();

    updateFolderWatch();
    // Announcing an unchanged list rebuilt every page.
    if (tracks == m_tracks)
        return;

    const QVariantList before = m_tracks;
    beginResetModel();
    m_tracks = tracks;
    rebuildVisibleRows();
    endResetModel();
    saveLibraryCache();
    noteDepartedSongs(before);
    emit changed();
    emit tracksChanged();
    emit visibleTracksChanged();
}

QStringList LibraryController::folders() const {
    return m_folders;
}

int LibraryController::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_visibleRows.size();
}

QVariant LibraryController::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleRows.size())
        return {};
    if (role == TrackRole)
        return m_tracks.at(m_visibleRows.at(index.row()));
    return {};
}

QHash<int, QByteArray> LibraryController::roleNames() const {
    return {{TrackRole, "track"}};
}

bool LibraryController::selfCheck() {
    SelfCheck check("Library");
    check.expect(checkSortKeys(), "sort keys");
    check.expect(checkFilters(), "filters");
    check.expect(checkLyricSearch(), "lyric search");
    check.expect(checkRecap(), "listening recap");
    check.expect(listening_import::selfCheck(), "listening history import");
    check.expect(checkTagEdits(), "tag edits");
    check.expect(checkPlaylistMatches(), "playlists from another device");
    check.expect(checkSimilarTracks(), "similar tracks");
    check.expect(checkFolders(), "folders");
    check.expect(checkAlbumsAndMoves(), "albums and moved songs");
    return check.passed();
}

bool LibraryController::checkSortKeys() {
    LibraryController library;
    SelfCheck check("Library sort keys");
    const std::pair<QString, QString> folderUrls[] = {
        {"file:///home/music/Live%20Sets", "/home/music/Live Sets"},
        {"file:///home/music/%2520", "/home/music/%20"},
        {"https://example.com/music", ""},
        {"", ""},
    };
    for (const auto &[url, expected] : folderUrls) {
        QString path;
        const bool called =
            QMetaObject::invokeMethod(&library, "localPath", Q_RETURN_ARG(QString, path), Q_ARG(QUrl, QUrl(url)));
        check.expect(called && path == expected, "turns a folder link into a path");
    }

    check.expect(splitArtists(QStringLiteral("21 Savage & Metro Boomin")) ==
                     QStringList{QStringLiteral("21 Savage"), QStringLiteral("Metro Boomin")},
                 "splits collaborating artists");
    check.expect(splitArtists(QStringLiteral("A feat. B, C; D / E featuring F")) ==
                     QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("D"),
                                 QStringLiteral("E"), QStringLiteral("F")},
                 "splits artists at every delimiter");
    LibraryController searched;
    searched.m_tracks = {QVariantMap{{"filePath", "/a.flac"}, {"title", QStringLiteral("Déjà Vu")}, {"artist", "!!!"}}};
    searched.rebuildVisibleRows();
    const auto finds = [&searched](const QString &query) {
        searched.setSearchFilter(query, "ALL", {}, 0);
        return searched.visibleTracks().size() == 1;
    };
    check.expect(finds("deja vu") && finds("!!!") && !finds("dejb"), "finds songs without their accents");
    searched.m_tracks = {QVariantMap{{"filePath", "/b.flac"}, {"title", QStringLiteral("野球")}}};
    check.expect(finds(QStringLiteral("野球")) && !finds(QStringLiteral("𠮷野")), "tells rare characters apart");
    check.expect(sortKey(QStringLiteral("The Beatles")) == QStringLiteral("beatles"), "sorts without \"The\"");
    check.expect(sortKey(QStringLiteral("\"A\" Hero")) == QStringLiteral("hero"), "sorts without quoted articles");
    check.expect(sortKey(QStringLiteral("(Untitled)\u00a0")) == QStringLiteral("untitled"),
                 "sorts without brackets and spaces");
    check.expect(sortKey(QStringLiteral("---")) == QStringLiteral("---"), "keeps a key made only of punctuation");
    check.expect(compareSortKeys(QStringLiteral("1989"), QStringLiteral("Abbey Road")) < 0,
                 "sorts numbers before letters");
    check.expect(compareSortKeys(QStringLiteral("The Beatles"), QStringLiteral("Bee Gees")) < 0,
                 "sorts by the key without \"The\"");
    check.expect(compareSortKeys(QStringLiteral("Émile"), QStringLiteral("1989")) > 0,
                 "sorts accented letters as letters");
    check.expect(compareSortKeys(QStringLiteral("Кино"), QStringLiteral("#1 Hits")) > 0,
                 "sorts other alphabets as letters");
    const auto song = [](const char *title, int disc, int track) {
        return QVariantMap{
            {"filePath", title}, {"title", title}, {"album", "A"}, {"discNumber", disc}, {"trackNumber", track}};
    };
    library.m_tracks = {song("b", 0, 0), song("a", 1, 2), song("d", 2, 1), song("c", 0, 1)};
    library.setLibraryFilter({}, "ALL", {}, "album", true, {}, 0);
    QString order;
    for (const int row : std::as_const(library.m_visibleRows))
        order += library.m_tracks.at(row).toMap().value("title").toString();
    check.expect(order == "cabd", "sorts an album by disc and number, with unnumbered songs last on their disc");
    check.expect(indexLetter(QStringLiteral("The Beatles")) == QStringLiteral("B"), "indexes without \"The\"");
    check.expect(indexLetter(QStringLiteral("émile")) == QStringLiteral("E"), "indexes accented letters");
    check.expect(indexLetter(QStringLiteral("1989")) == QStringLiteral("#"), "indexes numbers under #");
    check.expect(indexLetter(QStringLiteral("Кино")) == QStringLiteral("#"), "indexes other alphabets under #");
    check.expect(indexLetter(QString()) == QStringLiteral("#"), "indexes a blank name under #");
    return check.passed();
}

bool LibraryController::checkFilters() {
    LibraryController library;
    SelfCheck check("Library filters");
    library.m_tracks = {
        QVariantMap{
            {"filePath", "C:/Music/keep.flac"}, {"title", "Keep"}, {"format", "FLAC"}, {"durationSeconds", 180}},
        QVariantMap{
            {"filePath", "C:/Music/hidden/song.mp3"}, {"title", "Hidden"}, {"format", "MP3"}, {"durationSeconds", 180}},
        QVariantMap{{"filePath", "C:/Music/clip.aac"}, {"title", "Clip"}, {"format", "AAC"}, {"durationSeconds", 10}},
        QVariantMap{{"filePath", "C:/Music/alternate.wav"},
                    {"title", "Alternate"},
                    {"format", "WAV"},
                    {"durationSeconds", 180}},
    };

    library.setLibraryFilter({}, "ALL", {}, "title", true, {"C:/Music/hidden"}, 30);
    check.expect(library.trackCount() == 2, "leaves out excluded folders and short clips");
    check.expect(library.visibleTrackCount() == 2, "shows every song left");
    const QVariantList found =
        library.tracksForPaths({"C:\\Music\\keep.flac", "C:/Music/hidden/song.mp3", "#comment", "C:/Music/keep.flac"});
    check.expect(found.size() == 4, "answers every path asked for");
    check.expect(found.value(0).toMap().value("title") == "Keep", "finds a song by its path");
    check.expect(found.value(1).toMap().isEmpty(), "finds no song in an excluded folder");
    check.expect(found.value(2).toMap().isEmpty(), "finds no song for a playlist comment");
    check.expect(found.value(3).toMap().value("title") == "Keep", "finds a song asked for twice");
#ifdef Q_OS_WIN
    check.expect(library.tracksForPaths({"file:///C:/Music/ALTERNATE.wav"}).value(0).toMap().value("title") ==
                     "Alternate",
                 "finds a song by its file link");
#endif
    check.expect(library.availablePaths() == QStringList{"C:/Music/keep.flac", "C:/Music/alternate.wav"},
                 "lists the paths it shows");

    const QVariantMap home = library.homeRecommendations(
        {{"C:/Music/keep.flac", 3}}, {{"C:/Music/keep.flac", 50}, {"C:/Music/alternate.wav", 100}},
        {{"C:/Music/alternate.wav", true}}, {QVariantMap{{"filePath", "C:\\Music\\keep.flac"}, {"title", "Keep"}}});
    const auto titles = [&](const char *shelf) {
        QStringList result;
        for (const QVariant &track : home.value(shelf).toList())
            result.append(track.toMap().value("title").toString());
        return result;
    };
    check.expect(titles("quickPicks") == QStringList{"Alternate"}, "quick picks");
    check.expect(titles("heavyRotation") == QStringList{"Keep"}, "heavy rotation");
    check.expect(titles("recentlyPlayed") == QStringList{"Keep"}, "recently played");
    check.expect(titles("recentlyAdded") == QStringList{"Alternate", "Keep"}, "recently added");
    check.expect(titles("forgottenFavs").isEmpty(), "forgotten favourites");
    check.expect(home.value("spotlight").toMap().value("title") == "Alternate", "spotlight");
    check.expect(library.data(library.index(0, 0), TrackRole).toMap().value("filePath").toString() ==
                     "C:/Music/alternate.wav",
                 "sorts the library");
    library.setLibraryFilter({}, "FAVORITES", {{"c:/music/keep.flac", true}}, "title", true, {"C:/Music/hidden"}, 30);
    check.expect(library.visibleTrackCount() == 1, "matches favourites whatever the path's case");

    library.setAddedDates({{"C:/Music/keep.flac", 50}, {"C:/Music/alternate.wav", 100}});
    library.setLibraryFilter({}, "RECENTLY_ADDED", {}, "newest", true, {"C:/Music/hidden"}, 30);
    check.expect(library.visibleTracks().value(0).toMap().value("title") == "Alternate", "shows the newest song first");
    library.setAddedDates({{"C:/Music/keep.flac", 200}, {"C:/Music/alternate.wav", 100}});
    check.expect(library.visibleTracks().value(0).toMap().value("title") == "Keep", "follows a newer date");
    const QVariantMap album = library.catalogGroups().value("albums").toList().value(0).toMap();
    check.expect(album.value("duration").toInt() == 360 && album.value("added").toInt() == 200,
                 "adds up an album's length and takes its newest song's date");

    library.setSearchFilter({}, "FLAC", {}, 0);
    const QVariantMap groups = library.catalogGroups();
    check.expect(library.trackCount() == 4, "searches every song");
    check.expect(library.visibleTrackCount() == 2, "shows songs of the chosen format");
    check.expect(library.firstPlayableTrack().value("filePath").toString() == "C:/Music/keep.flac",
                 "plays the first song shown");
    check.expect(groups.value("artists").toList().size() == 1, "groups the songs shown by artist");
    check.expect(groups.value("albums").toList().size() == 1, "groups the songs shown by album");

    library.m_tracks = {
        QVariantMap{{"filePath", "/Music/Live/song.flac"}},
        QVariantMap{{"filePath", "/Music/Live/Encore/song.flac"}},
        QVariantMap{{"filePath", "/Music/Live Sessions/song.flac"}},
        QVariantMap{{"filePath", "/Music/live/song.flac"}},
    };
    // Windows paths ignore case.
#ifdef Q_OS_WIN
    const int outsideLive = 1;
#else
    const int outsideLive = 2;
#endif
    for (const QString &folder : {QString("/Music/Live"), QString("/Music/Live/")}) {
        library.setSearchFilter({}, "ALL", {folder}, 0);
        check.expect(library.trackCount() == outsideLive, "excludes a folder and the folders inside it");
        check.expect(library.firstPlayableTrack().value("filePath").toString() == "/Music/Live Sessions/song.flac",
                     "keeps a folder whose name only starts the same");
        check.expect(library.playbackTracks().size() == library.trackCount(), "plays only songs shown");
    }
    const QVariantList candidates = {QVariantMap{{"filePath", "/Music/Live/song.flac"}},
                                     QVariantMap{{"filePath", "/Music/Live Sessions/song.flac"}}};
    const QVariantList inside = tracksInFolders(candidates, {"/Music/Live"});
    check.expect(inside.size() == 1, "finds songs in a folder");
    check.expect(inside.value(0).toMap().value("filePath") == "/Music/Live/song.flac",
                 "finds only songs in that folder");
    library.setSearchFilter({}, "ALL", {"/"}, 0);
    check.expect(library.trackCount() == 0, "excludes everything under the root");
    return check.passed();
}

bool LibraryController::checkLyricSearch() {
    LibraryController library;
    SelfCheck check("Library lyric search");
    library.m_tracks = {
        QVariantMap{{"filePath", "a.flac"},
                    {"lyrics", "[ar:Queen]\n[00:01.00]Don't stop me now\n[00:04.00]Having a time"}},
        QVariantMap{{"filePath", "b.flac"}, {"lyrics", "Now stop, me don't"}},
        QVariantMap{{"filePath", "c.flac"}, {"lyrics", "Stopping by"}},
    };
    library.readLyrics();
    const QVariantList hits = library.lyricMatches("DONT stop me");
    const auto hit = [&hits](int i) { return hits.value(i).toMap(); };
    check.expect(hits.size() == 2, "finds every song with the words");
    check.expect(hit(0).value("track").toMap().value("filePath") == "a.flac", "ranks the song with the line first");
    check.expect(hit(0).value("line").toString() == "Don't stop me now", "shows the matching line without its time");
    check.expect(hit(1).value("track").toMap().value("filePath") == "b.flac", "finds the words in any order");
    check.expect(library.lyricMatches("stopp").size() == 1, "matches the start of a word");
    check.expect(library.lyricMatches("me").isEmpty(), "ignores a search too short to mean anything");
    return check.passed();
}

bool LibraryController::checkFolders() {
    SelfCheck check("Library folders");
    // Keeps test folders out of the real library.
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir music;
    // A non-system script name, with a file the scan finds by extension.
    const QString present = music.filePath(QStringLiteral("\u0938\u0902\u0917\u0940\u0924"));
    const QString missing = music.filePath("Unplugged");
    QDir().mkpath(present);
    QFile song(present + "/New.wav");
    check.expect(song.open(QIODevice::WriteOnly), "writes a test file");
    song.close();
    const QString kept = missing + "/Kept.flac";
    {
        LibraryController library;
        library.m_folders = {present, missing};
        library.m_tracks = {QVariantMap{{"filePath", kept}}, QVariantMap{{"filePath", present + "/Deleted.flac"}}};
        library.setFolderPaths({present, missing});
        check.expect(library.folders() == QStringList{present, missing}, "keeps a folder that isn't there");
        // Each folder's scan starts the next.
        while (library.m_scanProcess.state() != QProcess::NotRunning && library.m_scanProcess.waitForFinished())
            continue;
        const QStringList paths = library.availablePaths();
        check.expect(paths.contains(kept), "keeps the songs of a folder that isn't there");
        check.expect(paths.contains(present + "/New.wav"), "scans a folder named in another script");
        check.expect(paths.size() == 2, "drops a song deleted from a folder that is there");
        library.m_autoScan = false;
        library.setMissingFolders({missing});
        check.expect(library.isOnMissingFolder(kept) && !library.isOnMissingFolder(present + "/New.wav"),
                     "knows which songs can't be reached");
        const QVariantList pickable = library.pickableTracks({});
        check.expect(pickable.size() == 1 &&
                         pickable.first().toMap().value("filePath").toString() == present + "/New.wav",
                     "picks no songs that can't be reached");
        check.expect(!library.isOnMissingFolder(missing + " 2/Song.flac"), "tells folders with similar names apart");
        library.setMissingFolders({});
        check.expect(!library.isOnMissingFolder(kept), "takes a song back once its drive is");
        library.m_autoScan = true;
        const QString inner = present + "/Inner.flac";
        library.m_folders = {present, music.path()};
        library.m_tracks = {QVariantMap{{"filePath", inner}, {"title", "Old"}}};
        library.m_scannedTracks = {{music.path(), {QVariantMap{{"filePath", inner}, {"title", "New"}}}}};
        library.finishScan();
        check.expect(library.m_tracks.size() == 1 && library.m_tracks.first().toMap().value("title") == "New",
                     "takes a song's new details from whichever folder was scanned");
        library.m_folders = {present, missing};
        library.m_tracks = {QVariantMap{{"filePath", kept}}};
        library.removeFolder(missing);
        check.expect(!library.folders().contains(missing) && !library.availablePaths().contains(kept),
                     "drops a missing folder once it's removed");
        library.m_scanProcess.kill();
        library.m_scanProcess.waitForFinished();
    }
    QFile::remove(libraryCacheFilePath());
    QFile::remove(settingsFilePath());
    return check.passed();
}

bool LibraryController::checkTagEdits() {
    SelfCheck check("Library tag edits");
    // Half a second of 8 kHz silence is enough for TagLib.
    QTemporaryDir tagDir;
    const QString wavPath = tagDir.filePath("tags.wav");
    QFile wav(wavPath);
    if (!wav.open(QIODevice::WriteOnly)) {
        check.expect(false, "writes a test file");
        return check.passed();
    }
    QDataStream wavOut(&wav);
    wavOut.setByteOrder(QDataStream::LittleEndian);
    wavOut.writeRawData("RIFF", 4);
    wavOut << quint32(36 + 8000);
    wavOut.writeRawData("WAVEfmt ", 8);
    wavOut << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    wavOut.writeRawData("data", 4);
    wavOut << quint32(8000);
    wavOut.writeRawData(QByteArray(8000, '\0').constData(), 8000);
    wav.close();
    LibraryController tagged;
    tagged.m_tracks = {QVariantMap{{"filePath", wavPath}}};
    writeTrackInfo({{"filePath", wavPath}, {"title", "Keep"}, {"artist", "Old"}});
    QStandardPaths::setTestModeEnabled(true);
    const QVariantMap before{{"filePath", wavPath}, {"title", "Tags"}, {"artist", "Old"}, {"album", "Unknown Album"}};
    tagged.m_tracks = {before};
    lyrics::save(lyrics::keyFor(before), "La la", "You", true);
    const auto waitForChanges = [&] {
        tagged.m_fileChanges.waitForDone();
        QCoreApplication::sendPostedEvents(qApp);
    };
    tagged.updateTracksMetadata({wavPath}, {{"artist", "New"}}, {});
    waitForChanges();
    check.expect(lyrics::load(lyrics::keyFor(tagged.m_tracks.first().toMap())).text == "La la",
                 "keeps chosen lyrics with a song whose tags change");
    const TrackInfo saved = readTrackInfo(wavPath);
    check.expect(saved.artist == "New", "edits a tag on several songs");
    check.expect(saved.title == "Keep", "keeps the tags it wasn't asked to change");

    const QVariantMap edited = tagged.m_tracks.first().toMap();
    tagged.m_folders = {tagDir.path()};
    tagged.m_scannedTracks = {{tagDir.path(), {before}}};
    tagged.finishScan();
    check.expect(tagged.m_tracks.first().toMap() == edited, "keeps new tags when a scan read the file before them");
    tagged.m_scannedTracks = {{tagDir.path(), {before}}};
    tagged.finishScan();
    check.expect(tagged.m_tracks.first().toMap() == before, "takes a later scan's tags");
    tagged.m_tracks = {edited};
    tagged.updateTracksMetadata({wavPath}, {{"artist", "Newest"}}, {});
    tagged.m_fileChanges.waitForDone();
    // The scan finishes first, with the new tags.
    tagged.m_tracks = {readTrackInfo(wavPath).toMap()};
    waitForChanges();
    check.expect(lyrics::load(lyrics::keyFor(tagged.m_tracks.first().toMap())).text == "La la",
                 "keeps chosen lyrics when a scan sees the new tags first");
    tagged.m_folders.clear();

    const QString coverPath = tagDir.filePath("cover.png");
    QImage(4, 4, QImage::Format_RGB32).save(coverPath);
    check.expect(!tagged.hasEmbeddedArtwork(wavPath), "sees a file without a cover");
    tagged.embedArtwork({wavPath}, QUrl::fromLocalFile(coverPath).toString());
    waitForChanges();
    check.expect(readTrackInfo(wavPath).title == "Keep", "keeps the tags when saving a cover");
    check.expect(tagged.hasEmbeddedArtwork(wavPath), "sees the saved cover");
    check.expect(!extractEmbeddedArtwork(wavPath).isEmpty(), "shows the cover saved in a WAV file");

    const QString outsidePath = tagDir.filePath("outside.wav");
    QFile::copy(wavPath, outsidePath);
    tagged.m_tracks = {QVariantMap{{"filePath", wavPath}, {"title", "From library"}}};
    const QVariantList opened = tagged.openPaths({wavPath, coverPath, outsidePath});
    check.expect(opened.size() == 2, "opens only audio files");
    check.expect(opened.value(0).toMap().value("title").toString() == "From library",
                 "opens the library's copy of a file");
    check.expect(opened.value(1).toMap().value("title").toString() == "Keep", "reads the tags of a file it opens");
    return check.passed();
}

bool LibraryController::checkSimilarTracks() {
    SelfCheck check("Library similar tracks");
    LibraryController mixLibrary;
    mixLibrary.m_tracks = {
        QVariantMap{{"filePath", "/m/seed.flac"},
                    {"title", "/m/seed.flac"},
                    {"artist", "Ann"},
                    {"genre", "Jazz"},
                    {"year", 2001},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/close.flac"},
                    {"title", "/m/close.flac"},
                    {"artist", "Ann & Bo"},
                    {"genre", "Jazz; Soul"},
                    {"year", 2003},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/far.flac"},
                    {"title", "/m/far.flac"},
                    {"artist", "Cy"},
                    {"genre", "Metal"},
                    {"year", 1980},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/also.flac"},
                    {"title", "/m/also.flac"},
                    {"artist", "Ann"},
                    {"genre", "Jazz"},
                    {"year", 2001},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/played.flac"},
                    {"title", "/m/played.flac"},
                    {"artist", "Ann"},
                    {"genre", "Jazz"},
                    {"year", 2001},
                    {"durationSeconds", 180}},
    };
    mixLibrary.m_trackCount = int(mixLibrary.m_tracks.size());
    const QVariantMap seed = mixLibrary.m_tracks.first().toMap();
    const QVariantList mix = mixLibrary.similarTracks({seed}, {"/m/played.flac"}, {}, 10, {}, seed);
    check.expect(mix.size() == 3, "leaves out songs already in the queue");
    check.expect(mix.value(0).toMap().value("artist") != "Ann", "doesn't follow the seed with the same artist");
    const QVariantList alike =
        mixLibrary.similarTracks({seed}, {}, {}, 10, {}, seed, {}, {{"/m/far.flac", 0.9}, {"/m/also.flac", 0.5}});
    check.expect(alike.value(0).toMap().value("filePath") == "/m/far.flac",
                 "puts the server's sounds-alike picks first");
    const QVariantList served{QVariantMap{{"filePath", "jellyfin:1"}, {"title", "jellyfin 1"}, {"artist", "Dee"}},
                              QVariantMap{{"filePath", "subsonic:1"}, {"title", "subsonic 1"}, {"artist", "Eve"}},
                              QVariantMap{{"filePath", "subsonic:2"}, {"title", "subsonic 2"}, {"artist", "Flo"}}};
    check.expect(mixLibrary.similarTracks({seed}, {}, {}, 10, {}, seed, served).size() == 4,
                 "follows a song on this computer with others on it");
    const QVariantList sameServer = mixLibrary.similarTracks({served.at(1)}, {}, {}, 10, {}, {}, served);
    check.expect(sameServer.size() == 1 && sameServer.first().toMap().value("filePath") == "subsonic:2",
                 "follows a server's song with that server's");
    check.expect(mixLibrary.similarTracks({seed}, {}, {}, 10, {}, seed, served, {}, true).size() == 7,
                 "mixes every source when asked");
    QVariantMap copy = mixLibrary.m_tracks.at(1).toMap();
    copy.insert("filePath", "jellyfin:copy");
    check.expect(mixLibrary.similarTracks({seed}, {}, {}, 10, {}, seed, {copy}, {}, true).size() == 4,
                 "adds a song held twice only once");
    check.expect(mixLibrary.similarTracks({seed}, {"/m/close.flac"}, {}, 10, {}, seed, {copy}, {}, true).size() == 3,
                 "nor the other copy of one already in the queue");
    const QStringList heard{"/m/close.flac", "/m/far.flac", "/m/also.flac", "/m/played.flac"};
    check.expect(mixLibrary.similarTracks({seed}, {}, heard.mid(1), 10, {}, seed).size() == 1,
                 "leaves out heard songs while there are others");
    check.expect(mixLibrary.similarTracks({seed}, {}, heard, 10, {}, seed).size() == 4,
                 "returns to heard songs when nothing else is left");
    for (int i = 0; i < 200; ++i)
        mixLibrary.m_tracks.append(QVariantMap{{"filePath", QString("/m/metal%1.flac").arg(i)},
                                               {"title", QString("metal %1").arg(i)},
                                               {"artist", QString("Metal %1").arg(i)},
                                               {"genre", "Metal"},
                                               {"durationSeconds", 180}});
    for (int i = 0; i < 30; ++i)
        mixLibrary.m_tracks.append(QVariantMap{{"filePath", QString("/m/jazz%1.flac").arg(i)},
                                               {"title", QString("jazz %1").arg(i)},
                                               {"artist", QString("Jazz %1").arg(i)},
                                               {"genre", "Jazz"},
                                               {"durationSeconds", 180}});
    mixLibrary.m_trackCount = int(mixLibrary.m_tracks.size());
    const QVariantList close = mixLibrary.similarTracks({seed}, {}, {}, 20, {}, seed);
    check.expect(std::none_of(close.cbegin(), close.cend(),
                              [](const QVariant &track) { return track.toMap().value("genre") == "Metal"; }),
                 "keeps to close matches in a library full of others");
    for (int i = 0; i < 40; ++i)
        mixLibrary.m_tracks.append(QVariantMap{{"filePath", QString("/m/ann%1.flac").arg(i)},
                                               {"title", QString("ann %1").arg(i)},
                                               {"artist", "Ann"},
                                               {"genre", "Jazz"},
                                               {"durationSeconds", 180}});
    mixLibrary.m_trackCount = int(mixLibrary.m_tracks.size());
    const QVariantList varied = mixLibrary.similarTracks({seed}, {}, {}, 20, {}, seed);
    check.expect(varied.size() == 20 &&
                     std::count_if(varied.cbegin(), varied.cend(),
                                   [](const QVariant &track) { return track.toMap().value("artist") == "Ann"; }) <= 6,
                 "doesn't fill a mix with one artist");
    QVariantMap allAnn;
    for (int i = 0; i < 40; ++i)
        allAnn.insert(QString("/m/ann%1.flac").arg(i), 0.9);
    const QVariantList fromServer = mixLibrary.similarTracks({seed}, {}, {}, 20, {}, seed, {}, allAnn);
    check.expect(std::count_if(fromServer.cbegin(), fromServer.cend(),
                               [](const QVariant &track) { return track.toMap().value("artist") == "Ann"; }) <= 6,
                 "nor with one artist's server matches");
    return check.passed();
}

QString LibraryController::localPath(const QUrl &url) const {
    return url.toLocalFile();
}

namespace {
// Without extension, as a phone often has another format.
QString songFileName(const QString &path) {
    return QFileInfo(path).completeBaseName().toLower();
}

int sharedPathEnd(const QString &left, const QString &right) {
    if (songFileName(left) != songFileName(right))
        return 0;
    const QStringList a = left.split('/');
    const QStringList b = right.split('/');
    int shared = 1;
    while (shared < qMin(a.size(), b.size()) &&
           a[a.size() - 1 - shared].compare(b[b.size() - 1 - shared], Qt::CaseInsensitive) == 0)
        ++shared;
    return shared;
}

// Names like "01.mp3" are common, so a file name alone counts only without a title.
int playlistMatchScore(const QVariantMap &entry, const QVariantMap &track) {
    const bool sameSong = LibraryController::matchKey(entry) == LibraryController::matchKey(track);
    const QString path = QDir::fromNativeSeparators(track.value("filePath").toString());
    const int shared = sharedPathEnd(entry.value("filePath").toString(), path);
    const QString title = entry.value("title").toString();
    const bool sameTitle = title.compare(track.value("title").toString().trimmed(), Qt::CaseInsensitive) == 0;
    const int sharedNeeded = title.isEmpty() ? 1 : sameTitle ? 2 : 3;
    if (!sameSong && shared < sharedNeeded)
        return 0;
    // A copy on an unplugged drive is the last resort.
    return (sameSong ? 1000 : 0) + (QFileInfo::exists(path) ? 500 : 0) + shared;
}
} // namespace

// Playlists from other devices name foreign paths, so songs match by path tail or title and artist.
QVariantList LibraryController::parseM3u(const QString &filePath, int *entryCount) const {
    QVariantList entries = parseM3uPlaylist(filePath);
    if (entryCount)
        *entryCount = int(entries.size());
    QMultiHash<QString, int> byFileName;
    QMultiHash<QString, int> bySong;
    for (int i = 0; i < entries.size(); ++i) {
        const QVariantMap entry = entries[i].toMap();
        if (!entry.value("missing").toBool())
            continue;
        byFileName.insert(songFileName(entry.value("filePath").toString()), i);
        if (!entry.value("title").toString().isEmpty())
            bySong.insert(matchKey(entry), i);
    }

    struct Match {
        QVariantMap track;
        int score = 0;
        bool unsure = false;
    };
    QHash<int, Match> matches;
    if (!byFileName.isEmpty()) {
        for (const QVariant &value : m_tracks) {
            const QVariantMap track = value.toMap();
            const QList<int> named = byFileName.values(songFileName(track.value("filePath").toString()));
            const QList<int> titled = bySong.values(matchKey(track));
            if ((named.isEmpty() && titled.isEmpty()) || !isAvailable(track))
                continue;
            for (int index : QSet<int>(named.cbegin(), named.cend()) + QSet<int>(titled.cbegin(), titled.cend())) {
                const int score = playlistMatchScore(entries[index].toMap(), track);
                Match &best = matches[index];
                if (score > best.score)
                    best = {track, score, false};
                else if (score > 0 && score == best.score && matchKey(track) != matchKey(best.track))
                    best.unsure = true;
            }
        }
    }

    QVariantList tracks;
    for (int i = 0; i < entries.size(); ++i) {
        if (!entries[i].toMap().value("missing").toBool())
            tracks.append(entries[i]);
        else if (const Match match = matches.value(i); match.score > 0 && !match.unsure)
            tracks.append(match.track);
    }
    return tracks;
}

QVariantMap LibraryController::readPlaylist(const QString &filePath) const {
    int entryCount = 0;
    const QVariantList tracks = parseM3u(filePath, &entryCount);
    return {{"tracks", tracks}, {"entryCount", entryCount}};
}

bool LibraryController::checkPlaylistMatches() {
    SelfCheck check("Playlists from another device");
    QTemporaryDir folder;
    QFile playlist(folder.filePath("phone.m3u8"));
    check.expect(playlist.open(QIODevice::WriteOnly), "playlist file opens");
    playlist.write("#EXTM3U\n"
                   "#EXTINF:200,Ann - One\n/storage/emulated/0/Music/Ann/First/01.mp3\n"
                   "/storage/emulated/0/Music/Ann/Second/01.mp3\n"
                   "#EXTINF:200,Ann - Renamed\n/storage/emulated/0/Download/x.mp3\n"
                   "#EXTINF:200,Ann - Elsewhere\n/storage/emulated/0/Music/Bob/Third/01.mp3\n"
                   "/storage/emulated/0/Other/01.mp3\n");
    playlist.close();

    const auto song = [](const QString &path, const char *title) {
        return QVariantMap{{"filePath", path}, {"title", title}, {"artist", "Ann"}, {"durationSeconds", 200}};
    };
    LibraryController library;
    library.m_tracks = {song("D:/Songs/Ann/First/01.flac", "One"), song("D:/Songs/Ann/Second/01.mp3", "Two"),
                        song("D:/Songs/Ann/y.mp3", "Renamed")};
    QFile copy(folder.filePath("One.flac"));
    check.expect(copy.open(QIODevice::WriteOnly), "song file opens");
    copy.close();
    LibraryController withCopy;
    withCopy.m_tracks = library.m_tracks + QVariantList{song(copy.fileName(), "One")};
    check.expect(withCopy.parseM3u(playlist.fileName()).value(0).toMap().value("filePath") == copy.fileName(),
                 "prefers a copy that's there over one on an unplugged drive");
    QStringList found;
    for (const QVariant &track : library.parseM3u(playlist.fileName()))
        found.append(track.toMap().value("title").toString());
    check.expect(found.value(0) == "One", "finds a song in another format by its folders");
    check.expect(found.value(1) == "Two", "tells two files of one name apart by their folder");
    check.expect(found.value(2) == "Renamed", "finds a renamed file by title and artist");
    check.expect(found.size() == 3, "leaves out songs the library lacks or can't tell apart");
    return check.passed();
}

QString LibraryController::matchKey(const QVariantMap &track) {
    const QString title = track.value("title").toString().trimmed();
    return (title.isEmpty() ? track.value("fileName").toString().trimmed() : title).toLower() + QChar(0x1f) +
           track.value("artist").toString().trimmed().toLower();
}

void LibraryController::loadFolder(const QUrl &url) {
    QString path = localPath(url);

    if (path.isEmpty()) {
        return;
    }
    const QFileInfo info(path);
    if (info.isFile())
        path = info.absolutePath();
    if (!QDir(path).exists())
        return;

    QStringList paths = m_folders;
    if (!paths.contains(path))
        paths.append(path);
    setFolderPaths(paths);
}

void LibraryController::removeFolder(const QString &path) {
    QStringList paths = m_folders;
    paths.removeAll(path);
    setFolderPaths(paths);
}

QString LibraryController::artworkFor(const QString &filePath) {
    const auto cached = m_artworkUrls.constFind(filePath);
    if (cached != m_artworkUrls.cend())
        return *cached;
    const QString custom = customArtwork(filePath);
    if (!custom.isEmpty()) {
        m_artworkUrls.insert(filePath, custom);
        return custom;
    }
    const QString artworkUrl = CoverImageProvider::urlFor(filePath);
    m_artworkUrls.insert(filePath, artworkUrl);
    return artworkUrl;
}

void LibraryController::setCustomArtwork(const QString &filePath, const QString &artworkPath) {
    if (filePath.isEmpty() || artworkPath.isEmpty())
        return;
    m_artworkUrls.insert(filePath, artworkPath);
    SettingsController::setGlobalValue("artwork/custom/" + filePath, artworkPath);
    for (int i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        if (track.value("filePath").toString() == filePath) {
            track.insert("artworkUrl", artworkPath);
            m_tracks[i] = track;
            for (int r = 0; r < m_visibleRows.size(); ++r) {
                if (m_visibleRows[r] == i) {
                    const QModelIndex idx = index(r, 0);
                    emit dataChanged(idx, idx, {TrackRole});
                    break;
                }
            }
            break;
        }
    }
    emit changed();
    emit tracksChanged();
}

void LibraryController::setAlbumArtwork(const QString &album, const QString &artist, const QString &artworkPath) {
    if (album.isEmpty() || artworkPath.isEmpty())
        return;
    bool hasChanges = false;
    SettingsController::setGlobalValue("artwork/album/" + album.trimmed().toLower(), artworkPath);
    for (int i = 0; i < m_tracks.size(); ++i) {
        QVariantMap track = m_tracks[i].toMap();
        if (track.value("album").toString().trimmed().compare(album.trimmed(), Qt::CaseInsensitive) == 0) {
            if (artist.isEmpty() ||
                track.value("artist").toString().trimmed().compare(artist.trimmed(), Qt::CaseInsensitive) == 0) {
                const QString path = track.value("filePath").toString();
                track.insert("artworkUrl", artworkPath);
                m_artworkUrls.insert(path, artworkPath);
                SettingsController::setGlobalValue("artwork/custom/" + path, artworkPath);
                m_tracks[i] = track;
                hasChanges = true;
                for (int r = 0; r < m_visibleRows.size(); ++r) {
                    if (m_visibleRows[r] == i) {
                        const QModelIndex idx = index(r, 0);
                        emit dataChanged(idx, idx, {TrackRole});
                        break;
                    }
                }
            }
        }
    }
    if (hasChanges) {
        emit changed();
        emit tracksChanged();
    }
}

QVariantList LibraryController::tracksForPaths(const QVariantList &paths) const {
    QHash<QString, QList<int>> wanted;
    for (int i = 0; i < paths.size(); ++i) {
        const QString key = pathKey(paths[i].toString());
        if (!key.isEmpty())
            wanted[key].append(i);
    }
    QVariantList result(paths.size(), QVariantMap());
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        const auto match = wanted.constFind(pathKey(track.value("filePath").toString()));
        if (match == wanted.cend() || !isAvailable(track))
            continue;
        for (int index : *match)
            result[index] = track;
    }
    return result;
}

QVariantList LibraryController::openPaths(const QStringList &paths) {
    QVariantList tracks;
    QList<qsizetype> fileSlots;
    QVariantList files;
    const QMimeDatabase mimeTypes;
    for (const QString &path : paths) {
        const QFileInfo file(path);
        if (file.isDir()) {
            loadFolder(QUrl::fromLocalFile(file.absoluteFilePath()));
            continue;
        }
        const QString suffix = file.suffix().toLower();
        if (suffix == "m3u" || suffix == "m3u8") {
            tracks += parseM3u(file.absoluteFilePath());
            continue;
        }
        // Anything decodable, so audio in video containers plays.
        const QString mime = mimeTypes.mimeTypeForFile(file).name();
        if (!file.isFile() || !(mime.startsWith("audio/") || mime.startsWith("video/")))
            continue;
        fileSlots.append(tracks.size());
        tracks.append(QVariant());
        files.append(file.absoluteFilePath());
    }

    const QVariantList known = tracksForPaths(files);
    for (qsizetype i = 0; i < files.size(); ++i) {
        const QVariantMap track = known[i].toMap();
        tracks[fileSlots[i]] = track.isEmpty() ? readTrackInfo(files[i].toString()).toMap() : track;
    }
    return tracks;
}

QString LibraryController::indexLetter(const QString &name) {
    const QString key = sortKey(name);
    // Accented letters sort with their plain one.
    const QChar first =
        key.isEmpty() ? QChar() : QString(key.at(0)).normalized(QString::NormalizationForm_D).at(0).toUpper();
    return first >= QLatin1Char('A') && first <= QLatin1Char('Z') ? QString(first) : QStringLiteral("#");
}

QVariantMap LibraryController::letterRows() const {
    if (m_sortMetric != "title" && m_sortMetric != "artist" && m_sortMetric != "album")
        return {};
    QVariantMap rows;
    for (int row = 0; row < m_visibleRows.size(); ++row) {
        const QVariantMap track = m_tracks.at(m_visibleRows.at(row)).toMap();
        QString name = track.value(m_sortMetric).toString();
        if (name.isEmpty() && m_sortMetric == "title")
            name = track.value("fileName").toString();
        const QString letter = indexLetter(name);
        if (!rows.contains(letter))
            rows.insert(letter, row);
    }
    return rows;
}

int LibraryController::compareNames(const QString &left, const QString &right) const {
    return compareSortKeys(left, right);
}

QStringList LibraryController::artistNames(const QString &artist) {
    return splitArtists(artist);
}

QStringList LibraryController::songTitlesBy(const QString &artist) const {
    // Built once, as photos load for every artist whose name others share.
    if (m_songTitlesByArtist.isEmpty()) {
        for (const QVariant &value : m_tracks) {
            const QVariantMap track = value.toMap();
            const QString title = track.value("title").toString().trimmed();
            if (title.isEmpty())
                continue;
            for (const QString &name : splitArtists(track.value("artist").toString())) {
                QStringList &titles = m_songTitlesByArtist[name.toLower()];
                if (titles.size() < 3 && !titles.contains(title, Qt::CaseInsensitive))
                    titles.append(title);
            }
        }
    }
    return m_songTitlesByArtist.value(artist.trimmed().toLower());
}

QStringList LibraryController::availablePaths() const {
    QStringList paths;
    paths.reserve(m_trackCount);
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        if (isAvailable(track))
            paths.append(track.value("filePath").toString());
    }
    return paths;
}

namespace {
QSet<QString> likedKeys(const QVariantMap &favorites) {
    QSet<QString> keys;
    for (auto it = favorites.cbegin(); it != favorites.cend(); ++it) {
        if (it.value().toBool())
            keys.insert(favoriteKey(it.key()));
    }
    return keys;
}

QList<QVariantMap> recentlyPlayedFrom(const QVariantList &history, const QHash<QString, QVariantMap> &tracksByPath) {
    QList<QVariantMap> recent;
    QSet<QString> identities;
    for (const QVariant &value : history) {
        const QVariantMap track = tracksByPath.value(pathKey(value.toMap().value("filePath").toString()));
        if (!track.isEmpty() && !identities.contains(trackIdentity(track))) {
            identities.insert(trackIdentity(track));
            recent.append(track);
        }
    }
    return recent;
}

QVariantList shelf(const QList<QVariantMap> &tracks, qsizetype limit) {
    QVariantList result;
    for (qsizetype i = 0; i < qMin(limit, tracks.size()); ++i)
        result.append(tracks[i]);
    return result;
}
} // namespace

QVariantMap LibraryController::homeRecommendations(const QVariantMap &playCounts, const QVariantMap &seenAt,
                                                   const QVariantMap &favorites, const QVariantList &history) const {
    const auto path = [](const QVariantMap &track) { return track.value("filePath").toString(); };
    QList<QVariantMap> tracks;
    QHash<QString, QVariantMap> tracksByIdentity;
    QHash<QString, QVariantMap> tracksByPath;
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        const QString identity = trackIdentity(track);
        if (!isAvailable(track) || identity.isEmpty())
            continue;
        if (!tracksByIdentity.contains(identity)) {
            tracksByIdentity.insert(identity, track);
            tracks.append(track);
        }
        tracksByPath.insert(pathKey(path(track)), tracksByIdentity.value(identity));
    }

    QSet<QString> played;
    for (const QVariant &value : history)
        played.insert(trackIdentity(value.toMap()));
    const QSet<QString> favoriteKeys = likedKeys(favorites);

    QList<QVariantMap> unplayed;
    QList<QVariantMap> ranked;
    QList<QVariantMap> added;
    QList<QVariantMap> forgotten;
    for (const QVariantMap &track : std::as_const(tracks)) {
        const bool wasPlayed = played.contains(trackIdentity(track));
        if (!wasPlayed)
            unplayed.append(track);
        if (playCounts.value(path(track)).toInt() > 0)
            ranked.append(track);
        if (seenAt.value(path(track)).toDouble() > 0)
            added.append(track);
        if (!wasPlayed && favoriteKeys.contains(favoriteKey(path(track))))
            forgotten.append(track);
    }

    QRandomGenerator *random = QRandomGenerator::global();
    std::shuffle(unplayed.begin(), unplayed.end(), *random);
    // Shuffled first so equal counts don't follow library order.
    std::shuffle(ranked.begin(), ranked.end(), *random);
    std::stable_sort(ranked.begin(), ranked.end(), [&](const QVariantMap &left, const QVariantMap &right) {
        return playCounts.value(path(left)).toInt() > playCounts.value(path(right)).toInt();
    });
    std::stable_sort(added.begin(), added.end(), [&](const QVariantMap &left, const QVariantMap &right) {
        return seenAt.value(path(left)).toDouble() > seenAt.value(path(right)).toDouble();
    });

    return {{"spotlight", unplayed.isEmpty() ? QVariantMap() : unplayed.first()},
            {"quickPicks", shelf(unplayed, 8)},
            {"heavyRotation", shelf(ranked, 10)},
            {"recentlyPlayed", shelf(recentlyPlayedFrom(history, tracksByPath), 10)},
            {"recentlyAdded", shelf(added, 10)},
            {"forgottenFavs", forgotten.size() >= 3 ? shelf(forgotten, 10) : QVariantList()}};
}

void LibraryController::updateTracksMetadata(const QStringList &filePaths, const QVariantMap &changes,
                                             const QJSValue &done) {
    QVariantList tracks;
    for (const QString &filePath : filePaths) {
        QVariantMap metadata = changes;
        metadata.insert("filePath", filePath);
        tracks.append(metadata);
    }
    updateEachTrackMetadata(tracks, done);
}

void LibraryController::updateEachTrackMetadata(const QVariantList &tracks, const QJSValue &done) {
    const auto changed = std::make_shared<QVariantList>();
    const auto lyricsKeys = std::make_shared<QList<std::pair<QString, QString>>>();
    changeFiles(
        [tracks, changed, lyricsKeys] {
            QStringList failed;
            for (const QVariant &value : tracks) {
                const QVariantMap metadata = value.toMap();
                const QString filePath = metadata.value("filePath").toString();
                const QString lyricsBefore = lyrics::keyFor(readTrackInfo(filePath).toMap());
                QString error;
                if (writeTrackInfo(metadata, &error)) {
                    changed->append(readTrackInfo(filePath).toMap());
                    lyricsKeys->append({lyricsBefore, lyrics::keyFor(changed->constLast().toMap())});
                } else {
                    qWarning().noquote() << "METADATA_UPDATE_FAILED:" << filePath << error;
                    failed.append(filePath);
                }
            }
            return failed;
        },
        // On the main thread, so a lyrics choice made meanwhile isn't overwritten.
        [this, changed, lyricsKeys, done](const QStringList &failed) {
            for (const auto &[before, after] : std::as_const(*lyricsKeys))
                lyrics::keepChosen(before, after);
            applyTracks(*changed);
            if (!changed->isEmpty())
                publishTrackChanges();
            if (done.isCallable())
                done.call({qjsEngine(this)->toScriptValue(failed), qjsEngine(this)->toScriptValue(*changed)});
        });
}

void LibraryController::changeFiles(const std::function<QStringList()> &change,
                                    std::function<void(const QStringList &)> finish) {
    // One at a time, so two changes to a file can't collide.
    m_fileChanges.setMaxThreadCount(1);
    // finish can hold a QML callback, so it's released on the main thread.
    m_fileChanges.start([self = QPointer(this), change, finish = std::move(finish)]() mutable {
        const QStringList paths = change();
        QMetaObject::invokeMethod(qApp, [self, finish = std::move(finish), paths] {
            if (self)
                finish(paths);
        });
    });
}

QStringList LibraryController::moveToTrash(const QStringList &filePaths) {
    QStringList moved;
    for (const QString &filePath : filePaths) {
        if (!QFile::moveToTrash(filePath)) {
            qWarning().noquote() << "TRASH_FAILED:" << filePath;
            continue;
        }
        const auto isMoved = [&](const QVariant &track) {
            return track.toMap().value("filePath").toString() == filePath;
        };
        m_tracks.removeIf(isMoved);
        // A running scan would otherwise bring it back.
        for (QVariantList &found : m_scannedTracks)
            found.removeIf(isMoved);
        moved.append(filePath);
    }
    if (!moved.isEmpty())
        publishTrackChanges();
    return moved;
}

bool LibraryController::hasEmbeddedArtwork(const QString &filePath) const {
    return ::hasEmbeddedArtwork(filePath);
}

void LibraryController::countMissingArtwork(const QStringList &filePaths) {
    // Opening every file takes seconds.
    const int count = ++m_missingArtworkCount;
    QThreadPool::globalInstance()->start([self = QPointer(this), filePaths, count] {
        const auto missing = std::count_if(filePaths.cbegin(), filePaths.cend(),
                                           [](const QString &path) { return !::hasEmbeddedArtwork(path); });
        QMetaObject::invokeMethod(qApp, [self, missing, count] {
            // A newer request is the one that counts.
            if (self && count == self->m_missingArtworkCount)
                emit self->missingArtworkCounted(int(missing));
        });
    });
}

void LibraryController::embedArtwork(const QStringList &filePaths, const QString &artworkUrl) {
    QFile file(QUrl(artworkUrl).toLocalFile());
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning().noquote() << "ARTWORK_EMBED_FAILED: cover unreadable" << artworkUrl;
        return;
    }
    changeFiles(
        [filePaths, image = file.readAll()] {
            for (const QString &filePath : filePaths) {
                QString error;
                if (!writeEmbeddedArtwork(filePath, image, &error))
                    qWarning().noquote() << "ARTWORK_EMBED_FAILED:" << filePath << error;
            }
            return QStringList();
        },
        [](const QStringList &) {});
}

void LibraryController::applyTracks(QVariantList &tracks) {
    QHash<QString, QVariant *> changedByPath;
    for (QVariant &track : tracks)
        changedByPath.insert(track.toMap().value("filePath").toString(), &track);
    for (QVariant &value : m_tracks) {
        const QVariantMap existing = value.toMap();
        QVariant *changed = changedByPath.value(existing.value("filePath").toString());
        if (!changed)
            continue;
        QVariantMap track = changed->toMap();
        const QString artwork = existing.value("artworkUrl").toString();
        if (!artwork.isEmpty())
            track.insert("artworkUrl", artwork);
        lyrics::keepChosen(lyrics::keyFor(existing), lyrics::keyFor(track));
        *changed = track;
        value = track;
        m_changedDuringScan.insert(track.value("filePath").toString(), track);
    }
}

void LibraryController::publishTrackChanges() {
    m_cacheSave.start();
    beginResetModel();
    rebuildVisibleRows();
    endResetModel();
    emit changed();
    emit tracksChanged();
    emit visibleTracksChanged();
}

QVariantMap LibraryController::firstPlayableTrack() const {
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        if (isAvailable(track))
            return track;
    }
    return {};
}

QVariantList LibraryController::playbackTracks() const {
    QVariantList result;
    result.reserve(m_trackCount);
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        if (isAvailable(track))
            result.append(track);
    }
    return result;
}

namespace {
QSet<QString> lowercaseArtists(const QVariantMap &track) {
    QSet<QString> names;
    for (const QString &artist : splitArtists(track.value("artist").toString()))
        names.insert(artist.toLower());
    return names;
}

QVariantList drawMix(QList<QPair<double, QVariantMap>> keyed, const QVariantMap &soundsAlike, int limit,
                     const QVariantMap &previous) {
    // Drawing from the whole library instead lets its many weak matches crowd out the good ones.
    constexpr qsizetype closest = 30;
    constexpr int mostPerArtist = 6;
    const auto higher = [](const auto &a, const auto &b) { return a.first > b.first; };
    // Shuffled first, so equal matches don't come in library order.
    std::shuffle(keyed.begin(), keyed.end(), *QRandomGenerator::global());
    std::stable_sort(keyed.begin(), keyed.end(), higher);
    const auto fromServer = [&](const auto &candidate) {
        return soundsAlike.contains(candidate.second.value("filePath").toString());
    };
    std::stable_partition(keyed.begin(), keyed.end(), fromServer);
    // Or an artist with many songs here would fill the whole mix.
    QHash<QString, int> perArtist;
    QSet<QString> songs;
    QList<QPair<double, QVariantMap>> varied;
    for (const auto &candidate : std::as_const(keyed)) {
        // A computer and a server often hold the same song.
        const QString song = LibraryController::matchKey(candidate.second);
        if (songs.contains(song))
            continue;
        const QSet<QString> names = lowercaseArtists(candidate.second);
        if (std::any_of(names.cbegin(), names.cend(),
                        [&](const QString &name) { return perArtist.value(name) >= mostPerArtist; }))
            continue;
        for (const QString &name : names)
            ++perArtist[name];
        songs.insert(song);
        varied.append(candidate);
    }
    const qsizetype serverCount = std::count_if(varied.cbegin(), varied.cend(), fromServer);
    varied.resize(qMin(varied.size(), serverCount + qMax<qsizetype>(closest, limit)));
    // Weighted random draw, so each mix differs a little.
    for (auto &[weight, track] : varied)
        weight = std::pow(QRandomGenerator::global()->generateDouble(), 1 / weight);
    std::sort(varied.begin(), varied.begin() + serverCount, higher);
    std::sort(varied.begin() + serverCount, varied.end(), higher);

    // Repeats an artist only when no one else is left.
    QVariantList result;
    QSet<QString> lastArtists = lowercaseArtists(previous);
    while (result.size() < limit && !varied.isEmpty()) {
        qsizetype pick = 0;
        while (pick < varied.size() && lowercaseArtists(varied[pick].second).intersects(lastArtists))
            ++pick;
        if (pick == varied.size())
            pick = 0;
        lastArtists = lowercaseArtists(varied[pick].second);
        result.append(varied.takeAt(pick).second);
    }
    return result;
}
} // namespace

// Drawn from the closest matches to the seeds by co-listening, artist, genre and era; server matches first.
QVariantList LibraryController::similarAmong(const QVariantList &tracks, const QVariantList &seeds,
                                             const QStringList &excludePaths, const QStringList &heardPaths, int limit,
                                             const QVariantMap &favorites, const QVariantMap &previous,
                                             const QVariantMap &soundsAlike, bool everySource) {
    static const QRegularExpression genreSeparator(QStringLiteral("\\s*[,;/]\\s*"));
    const auto genres = [](const QVariantMap &track) {
        QSet<QString> result;
        for (const QString &genre : track.value("genre").toString().toLower().split(genreSeparator, Qt::SkipEmptyParts))
            result.insert(genre.trimmed());
        return result;
    };
    const ListeningHints hints = listeningAround(seeds);
    struct Seed {
        QString artist;
        QSet<QString> artists;
        QSet<QString> genres;
        int year;
        double share;
        QHash<QString, int> playedTogether;
        int mostTogether;
    };
    QList<Seed> profiles;
    double shares = 0;
    for (const QVariant &value : seeds) {
        const QVariantMap seed = value.toMap();
        const QHash<QString, int> together = hints.playedTogether.value(profiles.size());
        const double share = std::pow(0.6, profiles.size());
        const auto most = std::max_element(together.cbegin(), together.cend());
        profiles.append({seed.value("artist").toString(), lowercaseArtists(seed), genres(seed),
                         seed.value("year").toInt(), share, together, most == together.cend() ? 1 : *most});
        shares += share;
    }
    const auto pathKeys = [](const QStringList &paths) {
        QSet<QString> keys;
        for (const QString &path : paths)
            keys.insert(pathKey(path));
        return keys;
    };
    QSet<QString> excluded = pathKeys(excludePaths);
    for (const QVariant &seed : seeds)
        excluded.insert(pathKey(seed.toMap().value("filePath").toString()));
    const QSet<QString> heard = pathKeys(heardPaths);
    const QSet<QString> liked = likedKeys(favorites);
    QSet<QString> excludedSongs;
    QSet<QString> heardSongs;
    for (const QVariant &value : tracks + seeds) {
        const QVariantMap track = value.toMap();
        const QString path = pathKey(track.value("filePath").toString());
        if (excluded.contains(path))
            excludedSongs.insert(matchKey(track));
        else if (heard.contains(path))
            heardSongs.insert(matchKey(track));
    }

    const auto source = [](const QVariantMap &track) {
        const QString path = track.value("filePath").toString();
        return path.startsWith("subsonic:") ? 1 : path.startsWith("jellyfin:") ? 2 : 0;
    };
    const int seedSource = source(seeds.value(0).toMap());

    // The phone's weights, so mixes feel alike on both.
    QList<QPair<double, QVariantMap>> fresh;
    QList<QPair<double, QVariantMap>> again;
    for (const QVariant &value : tracks) {
        const QVariantMap track = value.toMap();
        const QString path = track.value("filePath").toString();
        const QString key = matchKey(track);
        if (excludedSongs.contains(key) || (!everySource && source(track) != seedSource))
            continue;
        const QString artist = track.value("artist").toString();
        const QSet<QString> trackArtists = lowercaseArtists(track);
        const QSet<QString> trackGenres = genres(track);
        const int year = track.value("year").toInt();
        double weight = 0;
        for (const Seed &seed : std::as_const(profiles)) {
            double match = 8.0 * seed.playedTogether.value(key) / seed.mostTogether;
            if (!artist.isEmpty() && artist.compare(seed.artist, Qt::CaseInsensitive) == 0)
                match += 4;
            else if (trackArtists.intersects(seed.artists))
                match += 2.5;
            const auto related = [&] {
                for (const QString &genre : trackGenres)
                    for (const QString &seedGenre : seed.genres)
                        if (genre.contains(seedGenre) || seedGenre.contains(genre))
                            return true;
                return false;
            };
            if (trackGenres.intersects(seed.genres))
                match += 2;
            else if (related())
                match += 1;
            if (seed.year > 0 && year > 0 && qAbs(seed.year - year) <= 5)
                match += 1;
            weight += match * seed.share / shares;
        }
        if (liked.contains(favoriteKey(path)))
            weight += 1.5;
        // A close match counts about as much as the same artist.
        weight += 4 * soundsAlike.value(path).toDouble();
        weight *= 1 - 0.8 * hints.skipRates.value(key);
        // Pushed down rather than left out, so a small library still has something.
        if (hints.playedRecently.contains(key))
            weight *= 0.2;
        (heardSongs.contains(key) ? again : fresh).append({qMax(weight, 0.01), track});
    }
    return drawMix(fresh.isEmpty() ? again : fresh, soundsAlike, limit, previous);
}

QVariantList LibraryController::pickableTracks(const QVariantList &serverTracks) const {
    QVariantList tracks = playbackTracks();
    if (!m_missingFolders.isEmpty())
        tracks.removeIf(
            [this](const QVariant &track) { return isOnMissingFolder(track.toMap().value("filePath").toString()); });
    return tracks + serverTracks;
}

QVariantList LibraryController::similarTracks(const QVariantList &seeds, const QStringList &excludePaths,
                                              const QStringList &heardPaths, int limit, const QVariantMap &favorites,
                                              const QVariantMap &previous, const QVariantList &serverTracks,
                                              const QVariantMap &soundsAlike, bool everySource) const {
    return similarAmong(pickableTracks(serverTracks), seeds, excludePaths, heardPaths, limit, favorites, previous,
                        soundsAlike, everySource);
}

void LibraryController::findSimilarTracks(const QVariantList &seeds, const QStringList &excludePaths,
                                          const QStringList &heardPaths, int limit, const QVariantMap &favorites,
                                          const QVariantMap &previous, const QVariantList &serverTracks,
                                          const QVariantMap &soundsAlike, bool everySource) {
    const int request = ++m_similarRequest;
    QThreadPool::globalInstance()->start([=, self = QPointer(this), tracks = pickableTracks(serverTracks)] {
        const QVariantList picks =
            similarAmong(tracks, seeds, excludePaths, heardPaths, limit, favorites, previous, soundsAlike, everySource);
        QMetaObject::invokeMethod(qApp, [self, picks, request] {
            // A newer request is the one that counts.
            if (self && request == self->m_similarRequest)
                emit self->similarTracksFound(picks);
        });
    });
}

namespace {
QString albumTitle(const QVariantMap &track) {
    const QString album = track.value("album").toString();
    return album.isEmpty() ? QString("Unknown Album") : album;
}

// A "CD 2" or "Disc 2" folder belongs to the album folder above it.
QString albumFolder(const QString &filePath) {
    static const QRegularExpression disc("^(cd|disc|disk)\\s*\\d+$", QRegularExpression::CaseInsensitiveOption);
    const QString folder = QFileInfo(QDir::fromNativeSeparators(filePath)).path();
    return disc.match(QFileInfo(folder).fileName().trimmed()).hasMatch() ? QFileInfo(folder).path() : folder;
}

// Same-titled albums by different artists stay apart. Without an album artist, an album is its songs' artist's when
// they all share one, or else its folder's, which keeps a compilation together.
QHash<QString, QString> albumKeys(const QVariantList &tracks) {
    QHash<QString, QSet<QString>> artistsByTitle;
    for (const QVariant &value : tracks) {
        const QVariantMap track = value.toMap();
        if (track.value("albumArtist").toString().trimmed().isEmpty())
            artistsByTitle[albumTitle(track)].insert(track.value("artist").toString().trimmed().toLower());
    }
    QHash<QString, QString> keys;
    for (const QVariant &value : tracks) {
        const QVariantMap track = value.toMap();
        const QString path = track.value("filePath").toString();
        const QString title = albumTitle(track);
        const QString albumArtist = track.value("albumArtist").toString().trimmed().toLower();
        const QSet<QString> artists = artistsByTitle.value(title);
        QString owner;
        if (track.value("album").toString().isEmpty())
            owner = QString();
        else if (!albumArtist.isEmpty())
            owner = albumArtist;
        else if (artists.size() == 1)
            owner = *artists.cbegin();
        else
            owner = QChar(0x1e) + albumFolder(path);
        keys.insert(path, title + QChar(0x1f) + owner);
    }
    return keys;
}

QHash<QString, QStringList> sameSongs(const QVariantList &departed, const QVariantList &tracks) {
    const auto songOf = [](const QVariantMap &track) {
        return track.value("title").toString().trimmed().toLower() + QChar(0x1f) +
               track.value("artist").toString().trimmed().toLower() + QChar(0x1f) +
               track.value("album").toString().trimmed().toLower();
    };
    QHash<QString, QVariantList> bySong;
    for (const QVariant &value : tracks) {
        const QVariantMap track = value.toMap();
        if (!track.value("title").toString().trimmed().isEmpty() && track.value("durationSeconds").toInt() > 0)
            bySong[songOf(track)].append(track);
    }
    QHash<QString, QStringList> same;
    for (const QVariant &value : departed) {
        const QVariantMap song = value.toMap();
        const int seconds = song.value("durationSeconds").toInt();
        if (seconds <= 0)
            continue;
        for (const QVariant &candidate : bySong.value(songOf(song))) {
            const QString path = candidate.toMap().value("filePath").toString();
            if (std::abs(candidate.toMap().value("durationSeconds").toInt() - seconds) <= 2 &&
                path != song.value("filePath").toString())
                same[song.value("filePath").toString()].append(path);
        }
    }
    return same;
}

QVariantMap movedSongs(const QVariantList &departed, const QVariantList &tracks) {
    QVariantMap moved;
    const QHash<QString, QStringList> same = sameSongs(departed, tracks);
    for (auto it = same.cbegin(); it != same.cend(); ++it) {
        if (it->size() == 1)
            moved.insert(it.key(), it->first());
    }
    return moved;
}

void addToGroup(QHash<QString, QVariantMap> &groups, const QString &key, const QVariantMap &track,
                const QVariantMap &initial) {
    auto it = groups.find(key);
    if (it != groups.end()) {
        it->insert("count", it->value("count").toInt() + 1);
        return;
    }
    QVariantMap group = initial;
    group.insert("track", track);
    group.insert("count", 1);
    groups.insert(key, group);
}

struct FormatCounts {
    int all = 0, lossless = 0, mp3 = 0, aac = 0;

    void add(const QString &format) {
        ++all;
        if (format == "FLAC" || format == "WAV" || format == "ALAC")
            ++lossless;
        else if (format == "MP3")
            ++mp3;
        else if (format == "AAC" || format == "M4A")
            ++aac;
    }

    QVariantMap toMap() const {
        return {{"ALL", all}, {"FLAC", lossless}, {"MP3", mp3}, {"AAC", aac}};
    }
};

// Songs at a drive's root go under Music.
std::pair<QString, QString> folderOf(const QString &path) {
    const int slash = path.lastIndexOf('/');
    const QString folderPath = slash < 0 ? QString("Music") : path.left(slash);
    const QString folderName = folderPath.section('/', -1);
    return {folderPath, folderName.isEmpty() ? QString("Music") : folderName};
}

// "rank" lets pages sort by number instead of calling back per pair.
QList<QVariantMap> sortedByName(const QHash<QString, QVariantMap> &groups) {
    QList<QVariantMap> list = groups.values();
    std::sort(list.begin(), list.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return compareSortKeys(a.value("name").toString(), b.value("name").toString()) < 0;
    });
    for (int i = 0; i < list.size(); ++i)
        list[i].insert("rank", i);
    return list;
}

void rankAlbumsByArtist(QList<QVariantMap> &albums) {
    QList<int> byArtist(albums.size());
    std::iota(byArtist.begin(), byArtist.end(), 0);
    const auto artistOf = [&albums](int i) { return albums[i].value("track").toMap().value("artist").toString(); };
    std::stable_sort(byArtist.begin(), byArtist.end(),
                     [&artistOf](int a, int b) { return compareSortKeys(artistOf(a), artistOf(b)) < 0; });
    for (int i = 0; i < byArtist.size(); ++i)
        albums[byArtist[i]].insert("artistRank", i);
}

QVariantList toVariantList(const QList<QVariantMap> &groups) {
    QVariantList result;
    result.reserve(groups.size());
    for (const QVariantMap &group : groups)
        result.append(group);
    return result;
}
} // namespace

QVariantMap LibraryController::catalogGroups() const {
    // Library and Search ask on every open.
    if (!m_catalogGroups.isEmpty())
        return m_catalogGroups;
    QHash<QString, QVariantMap> artists;
    QHash<QString, QVariantMap> albums;
    QHash<QString, QVariantMap> genres;
    QHash<QString, QVariantMap> folders;
    const QHash<QString, QString> keys = albumKeys(m_tracks);
    FormatCounts formats;
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        if (!isAvailable(track))
            continue;
        formats.add(track.value("format").toString().toUpper());
        for (const QString &artist : splitArtists(track.value("artist").toString()))
            addToGroup(artists, artist, track, {{"name", artist}});
        const QString album = albumTitle(track);
        const QString albumKey = keys.value(track.value("filePath").toString(), album);
        addToGroup(albums, albumKey, track, {{"name", album}});
        QVariantMap &group = albums[albumKey];
        group["year"] = std::max(group.value("year").toInt(), track.value("year").toInt());
        group["duration"] = group.value("duration").toInt() + track.value("durationSeconds").toInt();
        group["added"] = std::max(group.value("added").toDouble(), addedDate(track));
        group["modified"] = std::max(group.value("modified").toLongLong(), track.value("lastModified").toLongLong());
        const QString genre = track.value("genre").toString().trimmed().isEmpty()
                                  ? QString("Soundtrack")
                                  : track.value("genre").toString().trimmed();
        addToGroup(genres, genre, track, {{"name", genre}});

        const QString path = track.value("filePath").toString().replace('\\', '/');
        if (path.isEmpty())
            continue;
        const auto [folderPath, folderName] = folderOf(path);
        addToGroup(folders, folderPath, track, {{"name", folderName}, {"path", folderPath}});
    }

    QList<QVariantMap> albumList = sortedByName(albums);
    rankAlbumsByArtist(albumList);
    m_catalogGroups = {{"artists", toVariantList(sortedByName(artists))},
                       {"albums", toVariantList(albumList)},
                       {"genres", toVariantList(sortedByName(genres))},
                       {"folders", toVariantList(sortedByName(folders))},
                       {"formats", formats.toMap()}};
    return m_catalogGroups;
}

QString LibraryController::albumKey(const QVariantMap &track) const {
    if (m_albumKeys.isEmpty())
        m_albumKeys = albumKeys(m_tracks);
    return m_albumKeys.value(track.value("filePath").toString());
}

QVariantList LibraryController::albumTracks(const QString &key) const {
    if (m_albumKeys.isEmpty())
        m_albumKeys = albumKeys(m_tracks);
    QVariantList result;
    for (const QVariant &value : m_tracks) {
        if (m_albumKeys.value(value.toMap().value("filePath").toString()) == key && isAvailable(value.toMap()))
            result.append(value);
    }
    return result;
}

bool LibraryController::keepDataBeforeMoves() const {
    QDir data(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    if (data.exists("backup-before-moves"))
        return true;
    if (SettingsController *settings = SettingsController::instance())
        settings->sync();
    // Copied in full before it's named, so a failed copy is tried again next time.
    QTemporaryDir staging(data.filePath("backup-before-moves-XXXXXX"));
    if (!staging.isValid())
        return false;
    for (const QString &path : {data.filePath("play-counts.json"), data.filePath("seen-at.json"), settingsFilePath()}) {
        if (QFile::exists(path) && !QFile::copy(path, staging.filePath(QFileInfo(path).fileName())))
            return false;
    }
    staging.setAutoRemove(false);
    if (data.rename(staging.path(), data.filePath("backup-before-moves")))
        return true;
    staging.setAutoRemove(true);
    return false;
}

void LibraryController::noteDepartedSongs(const QVariantList &before) {
    QSet<QString> present;
    for (const QVariant &track : std::as_const(m_tracks))
        present.insert(track.toMap().value("filePath").toString());
    loadDeparted();
    const qsizetype count = m_departed.size();
    QSet<QString> departed;
    m_departed.removeIf([&](const QVariant &song) {
        const QString path = song.toMap().value("filePath").toString();
        if (present.contains(path) || departed.contains(path))
            return true;
        departed.insert(path);
        return false;
    });
    bool changed = m_departed.size() != count;
    QVariantList survivors;
    QVariantList leaving;
    for (const QVariant &value : before)
        (present.contains(value.toMap().value("filePath").toString()) ? survivors : leaving).append(value);
    // A deleted copy of a song still in the library didn't move.
    const QHash<QString, QStringList> copies = sameSongs(leaving, survivors);
    for (const QVariant &value : std::as_const(leaving)) {
        const QVariantMap track = value.toMap();
        const QString path = track.value("filePath").toString();
        if (path.isEmpty() || departed.contains(path) || copies.contains(path))
            continue;
        departed.insert(path);
        m_departed.append(QVariantMap{{"filePath", path},
                                      {"title", track.value("title")},
                                      {"artist", track.value("artist")},
                                      {"album", track.value("album")},
                                      {"durationSeconds", track.value("durationSeconds")}});
        changed = true;
    }
    // ponytail: newest 5000 kept; a bigger library moved at once would need more.
    if (m_departed.size() > 5000) {
        m_departed.remove(0, m_departed.size() - 5000);
        changed = true;
    }
    if (changed) {
        QSaveFile file(departedTracksFilePath());
        const QByteArray json = QJsonDocument::fromVariant(m_departed).toJson(QJsonDocument::Compact);
        if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit())
            qWarning() << "[LIBRARY] Could not save departed songs:" << file.errorString();
    }
    announceMoves();
}

void LibraryController::loadDeparted() {
    if (!m_departedLoaded) {
        QFile file(departedTracksFilePath());
        if (file.open(QIODevice::ReadOnly))
            m_departed = QJsonDocument::fromJson(file.readAll()).toVariant().toList();
        m_departedLoaded = true;
    }
}

void LibraryController::announceMoves() {
    loadDeparted();
    if (const QVariantMap moved = movedSongs(m_departed, m_tracks); !moved.isEmpty())
        emit songsMoved(moved);
}

QVariantList LibraryController::visibleTracks() const {
    QVariantList tracks;
    tracks.reserve(m_visibleRows.size());
    for (int row : m_visibleRows)
        tracks.append(m_tracks.at(row));
    return tracks;
}

void LibraryController::setLibraryFilter(const QString &query, const QString &filter, const QVariantMap &favorites,
                                         const QString &sortMetric, bool ascending, const QVariantList &excludedFolders,
                                         int shortClipSeconds) {
    setFilter(query, filter, true, filter == "FAVORITES", favorites, sortMetric, ascending, excludedFolders,
              shortClipSeconds);
}

void LibraryController::setAddedDates(const QVariantMap &seenAt) {
    m_addedDates = seenAt;
    m_catalogGroups.clear();
    if (m_sortMetric != "newest")
        return;
    beginResetModel();
    rebuildVisibleRows();
    endResetModel();
    emit visibleTracksChanged();
}

void LibraryController::setSearchFilter(const QString &query, const QString &format,
                                        const QVariantList &excludedFolders, int shortClipSeconds) {
    setFilter(query, format, false, false, {}, {}, true, excludedFolders, shortClipSeconds);
}

QVariantList LibraryController::lyricMatches(const QString &query) {
    const QString folded = foldedForSearch(query);
    if (folded.size() < 3)
        return {};
    if (!m_lyricsRead) {
        loadLyrics();
        return {};
    }

    const QString phrase = ' ' + folded;
    QStringList words = folded.split(' ');
    for (QString &word : words)
        word.prepend(' ');
    struct Hit {
        int score;
        int row;
        QString line;
    };
    QList<Hit> hits;
    for (const TrackLyrics &song : std::as_const(m_lyrics)) {
        Hit best{0, song.row, {}};
        for (int i = 0; i < song.folded.size() && best.score < 2; ++i) {
            const QString &line = song.folded[i];
            int score = 0;
            if (line.contains(phrase))
                score = 2;
            else if (std::all_of(words.cbegin(), words.cend(),
                                 [&line](const QString &word) { return line.contains(word); }))
                score = 1;
            if (score > best.score)
                best = {score, song.row, song.lines[i]};
        }
        if (best.score > 0)
            hits.append(best);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });

    QVariantList result;
    for (const Hit &hit : hits.mid(0, 20))
        result.append(QVariantMap{{"track", m_tracks[hit.row]}, {"line", hit.line}});
    return result;
}

QList<LibraryController::LyricsSource> LibraryController::lyricsSources() const {
    QList<LyricsSource> sources;
    for (int row = 0; row < m_tracks.size(); ++row) {
        const QVariantMap track = m_tracks[row].toMap();
        if (!isAvailable(track))
            continue;
        const QString text = track.value("lyrics").toString();
        sources.append({row, text, text.trimmed().isEmpty() ? lyrics::keyFor(track) : QString()});
    }
    return sources;
}

QList<LibraryController::TrackLyrics> LibraryController::indexLyrics(const QList<LyricsSource> &sources) {
    QList<TrackLyrics> index;
    for (const LyricsSource &source : sources) {
        const QStringList lines = sungLines(source.key.isEmpty() ? source.text : lyrics::load(source.key).text);
        if (!lines.isEmpty())
            index.append(indexedLyrics(source.row, lines));
    }
    return index;
}

void LibraryController::readLyrics() {
    m_lyrics = indexLyrics(lyricsSources());
    m_lyricsRead = true;
}

void LibraryController::loadLyrics() {
    m_lyricsWanted = true;
    if (m_lyricsRead || m_lyricsLoading)
        return;
    // Reading every lyrics file took over half a second on the UI thread.
    m_lyricsLoading = true;
    const int revision = m_lyricsRevision;
    QThreadPool::globalInstance()->start([self = QPointer(this), sources = lyricsSources(), revision] {
        QList<TrackLyrics> index = indexLyrics(sources);
        QMetaObject::invokeMethod(qApp, [self, index = std::move(index), revision]() mutable {
            if (!self)
                return;
            self->m_lyricsLoading = false;
            if (revision != self->m_lyricsRevision) {
                if (self->m_lyricsWanted)
                    self->loadLyrics();
                return;
            }
            self->m_lyrics = std::move(index);
            self->m_lyricsRead = true;
            ++self->m_lyricsRevision;
            emit self->lyricsChanged();
        });
    });
}

void LibraryController::releaseLyrics() {
    m_lyricsWanted = false;
    m_lyrics = {};
    m_lyricsRead = false;
    ++m_lyricsRevision;
}

LibraryController::TrackLyrics LibraryController::indexedLyrics(int row, const QStringList &lines) {
    TrackLyrics song{row, lines, {}};
    song.folded.reserve(lines.size());
    // A leading space lets one contains() match word starts.
    for (const QString &line : lines)
        song.folded.append(' ' + foldedForSearch(line));
    return song;
}

void LibraryController::addLyrics(const QString &key, const QString &text) {
    const QStringList lines = sungLines(text);
    // An index being built may have read this song already.
    if (m_lyricsLoading && !lines.isEmpty())
        ++m_lyricsRevision;
    if (!m_lyricsRead || lines.isEmpty())
        return;
    bool added = false;
    for (int row = 0; row < m_tracks.size(); ++row) {
        const QVariantMap track = m_tracks[row].toMap();
        if (!isAvailable(track) || !track.value("lyrics").toString().trimmed().isEmpty() ||
            lyrics::keyFor(track) != key)
            continue;
        qsizetype at = 0;
        while (at < m_lyrics.size() && m_lyrics[at].row < row)
            ++at;
        if (at < m_lyrics.size() && m_lyrics[at].row == row)
            m_lyrics[at] = indexedLyrics(row, lines);
        else
            m_lyrics.insert(at, indexedLyrics(row, lines));
        added = true;
    }
    if (added) {
        ++m_lyricsRevision;
        emit lyricsChanged();
    }
}

void LibraryController::setFilter(const QString &query, const QString &format, bool strictFormat, bool favoritesOnly,
                                  const QVariantMap &favorites, const QString &sortMetric, bool ascending,
                                  const QVariantList &excludedFolders, int shortClipSeconds) {
    QStringList folders;
    folders.reserve(excludedFolders.size());
    for (const QVariant &value : excludedFolders) {
        if (!value.toString().isEmpty())
            folders.append(folderPrefix(value.toString()));
    }
    QSet<QString> favoritePaths = likedKeys(favorites);

    const bool sortChanged = m_sortMetric != sortMetric || m_sortAscending != ascending;
    const bool availabilityChanged = m_excludedFolders != folders || m_shortClipSeconds != shortClipSeconds;
    const bool favoritesChanged = favoritesOnly && (m_favorites != favoritePaths);
    if (m_query == query && m_format == format && m_strictFormat == strictFormat && m_favoritesOnly == favoritesOnly &&
        !favoritesChanged && !sortChanged && !availabilityChanged) {
        m_favorites = std::move(favoritePaths);
        return;
    }

    m_query = query;
    m_format = format;
    m_strictFormat = strictFormat;
    m_favoritesOnly = favoritesOnly;
    m_favorites = std::move(favoritePaths);
    m_sortMetric = sortMetric;
    m_sortAscending = ascending;
    m_excludedFolders = std::move(folders);
    m_shortClipSeconds = shortClipSeconds;

    beginResetModel();
    if (sortChanged || availabilityChanged)
        rebuildVisibleRows();
    else
        filterVisibleRows();
    endResetModel();
    if (availabilityChanged)
        emit tracksChanged();
    emit visibleTracksChanged();
}

double LibraryController::addedDate(const QVariantMap &track) const {
    return m_addedDates.value(track.value("filePath").toString()).toDouble();
}

bool LibraryController::isAvailable(const QVariantMap &track) const {
    const QString filePath = track.value("filePath").toString();
    if (filePath.isEmpty())
        return false;
    if (const int duration = track.value("durationSeconds").toInt(); duration > 0 && duration < m_shortClipSeconds)
        return false;

    const QString path = normalizedPath(filePath);
    for (const QString &folder : m_excludedFolders) {
        if (path.startsWith(folder))
            return false;
    }
    return true;
}

namespace {
constexpr const char *kSearchFields[] = {"title", "fileName", "artist", "album"};

bool matchesFormat(const QString &filter, bool strict, const QString &format) {
    if (filter == "FLAC")
        return format == "FLAC" || (!strict && (format == "WAV" || format == "ALAC"));
    if (filter == "MP3")
        return format == "MP3";
    if (filter == "AAC")
        return format == "AAC" || format == "M4A";
    return true;
}

} // namespace

bool LibraryController::matchesQuery(const QVariantMap &track, const QString &query, const QString &folded) {
    return std::any_of(std::begin(kSearchFields), std::end(kSearchFields), [&](const char *field) {
        const QString text = track.value(field).toString();
        // Symbols alone fold to nothing.
        if (folded.isEmpty())
            return text.toLower().contains(query);
        auto it = m_foldedTexts.constFind(text);
        if (it == m_foldedTexts.constEnd())
            it = m_foldedTexts.insert(text, foldedForSearch(text));
        return it->contains(folded);
    });
}

bool LibraryController::matchesVisibleFilter(const QVariantMap &track) const {
    if (m_favoritesOnly && !m_favorites.contains(favoriteKey(track.value("filePath").toString())))
        return false;
    return matchesFormat(m_format, m_strictFormat, track.value("format").toString().toUpper());
}

namespace {
int compareField(const QVariantMap &a, const QVariantMap &b, const char *field) {
    return compareSortKeys(a.value(field).toString(), b.value(field).toString());
}

int compareByAlbum(const QVariantMap &a, const QVariantMap &b) {
    if (const int album = compareField(a, b, "album"); album != 0)
        return album;
    // No disc counts as disc one; no track number goes last.
    const auto place = [](const QVariantMap &track) {
        const int number = track.value("trackNumber").toInt();
        return std::pair(std::max(1, track.value("discNumber").toInt()), number > 0 ? number : INT_MAX);
    };
    if (place(a) != place(b))
        return place(a) < place(b) ? -1 : 1;
    return compareField(a, b, "title");
}

QString shownTitle(const QVariantMap &track) {
    const QString title = track.value("title").toString();
    return title.isEmpty() ? track.value("fileName").toString() : title;
}

int compareTracks(const QVariantMap &a, const QVariantMap &b, const QString &metric) {
    if (metric == "duration")
        return a.value("durationSeconds").toInt() - b.value("durationSeconds").toInt();
    if (metric == "album")
        return compareByAlbum(a, b);
    if (metric == "artist") {
        const int artist = compareField(a, b, "artist");
        return artist != 0 ? artist : compareField(a, b, "title");
    }
    const int title = compareSortKeys(shownTitle(a), shownTitle(b));
    return title != 0 ? title : compareField(a, b, "artist");
}
} // namespace

void LibraryController::rebuildVisibleRows() {
    m_sortedRows.clear();
    m_sortedRows.reserve(m_tracks.size());
    for (int row = 0; row < m_tracks.size(); ++row) {
        if (isAvailable(m_tracks.at(row).toMap()))
            m_sortedRows.append(row);
    }
    m_trackCount = int(m_sortedRows.size());

    if (!m_sortMetric.isEmpty()) {
        std::sort(m_sortedRows.begin(), m_sortedRows.end(), [this](int left, int right) {
            const QVariantMap a = m_tracks.at(left).toMap();
            const QVariantMap b = m_tracks.at(right).toMap();
            if (m_sortMetric == "newest") {
                // One scan gives all its songs the same date, so the file's own date orders them.
                const std::pair newestA(addedDate(a), a.value("lastModified").toLongLong());
                const std::pair newestB(addedDate(b), b.value("lastModified").toLongLong());
                if (newestA != newestB)
                    return newestA > newestB;
            }
            const int result = compareTracks(a, b, m_sortMetric);
            return m_sortAscending ? result < 0 : result > 0;
        });
    }
    filterVisibleRows();
}

void LibraryController::filterVisibleRows() {
    m_visibleRows.clear();
    const QString query = m_query.trimmed().toLower();
    const QString folded = foldedForSearch(query);
    for (const int row : std::as_const(m_sortedRows)) {
        const QVariantMap track = m_tracks.at(row).toMap();
        if (matchesVisibleFilter(track) && (query.isEmpty() || matchesQuery(track, query, folded)))
            m_visibleRows.append(row);
    }
}

void LibraryController::setFolderPaths(QStringList paths) {
    paths.removeAll(QString());
    // Missing folders, like unplugged drives, stay until removed in Settings.
    for (QString &path : paths)
        path = QFileInfo(path).absoluteFilePath();
    paths.removeDuplicates();
    const bool foldersChanged = (m_folders != paths);
    ++m_scanGeneration;
    m_folders = std::move(paths);

    if (m_tracks.isEmpty()) {
        loadLibraryCache();
    } else if (foldersChanged) {
        const QVariantList retained = tracksInFolders(m_tracks, m_folders);
        if (retained.size() != m_tracks.size()) {
            const QVariantList before = m_tracks;
            beginResetModel();
            m_tracks = retained;
            rebuildVisibleRows();
            endResetModel();
            saveLibraryCache();
            noteDepartedSongs(before);
        }
    }

    m_artworkUrls.clear();
    updateFolderWatch();
    emit changed();
    emit tracksChanged();
    emit visibleTracksChanged();

    m_scannedTracks.clear();
    m_changedDuringScan.clear();
    m_crashingFiles.clear();
    m_pendingScanPaths = m_folders;
    SettingsController::setGlobalValue("library/folders", m_folders);
    SettingsController::setGlobalValue("library/folder", m_folders.isEmpty() ? QString() : m_folders.first());
    if (m_scanProcess.state() != QProcess::NotRunning)
        m_scanProcess.kill();
    else if (!m_pendingScanPaths.isEmpty())
        startScan();
}

void LibraryController::scanNow() {
    setFolderPaths(m_folders);
}

bool LibraryController::autoScan() const {
    return m_autoScan;
}

void LibraryController::setAutoScan(bool on) {
    if (m_autoScan == on)
        return;
    m_autoScan = on;
    SettingsController::setGlobalValue("library/autoScan", on);
    emit autoScanChanged();
    if (!on) {
        // A change seen just before would otherwise still be scanned.
        m_watchDebounce.stop();
        m_changedFolders.clear();
    }
    // Catches up on what changed while it was off.
    if (on && !m_folders.isEmpty())
        scanNow();
}

void LibraryController::rescanChangedFolders() {
    // Finishes first, or steadily arriving files would restart it forever.
    if (m_scanProcess.state() != QProcess::NotRunning) {
        m_watchDebounce.start();
        return;
    }
    for (const QString &folder : std::as_const(m_folders)) {
        if (m_changedFolders.contains(folder))
            m_pendingScanPaths.append(folder);
    }
    m_changedFolders.clear();
    m_scannedTracks.clear();
    m_changedDuringScan.clear();
    // A damaged file may have been replaced since.
    m_crashingFiles.clear();
    startScan();
}

bool LibraryController::isOnMissingFolder(const QString &filePath) const {
    if (m_missingFolders.isEmpty())
        return false;
    const QString path = normalizedPath(filePath);
    return std::any_of(m_missingFolders.cbegin(), m_missingFolders.cend(),
                       [&](const QString &folder) { return path.startsWith(folderPrefix(folder)); });
}

void LibraryController::setMissingFolders(const QStringList &missing) {
    if (missing == m_missingFolders)
        return;
    const QStringList before = std::exchange(m_missingFolders, missing);
    emit missingFoldersChanged();
    // Songs may have changed while the drive was away.
    if (m_autoScan && std::any_of(before.cbegin(), before.cend(), [&](const QString &folder) {
            return m_folders.contains(folder) && !missing.contains(folder);
        }))
        scanNow();
}

void LibraryController::checkMissingFolders() {
    if (m_checkingFolders) {
        m_checkFoldersAgain = true;
        return;
    }
    m_checkingFolders = true;
    // A drive that's gone can take seconds to answer.
    QThreadPool::globalInstance()->start([self = QPointer(this), folders = m_folders] {
        QStringList missing;
        for (const QString &folder : folders) {
            if (!QFileInfo(folder).isDir())
                missing.append(folder);
        }
        QMetaObject::invokeMethod(qApp, [self, missing] {
            if (!self)
                return;
            self->m_checkingFolders = false;
            self->setMissingFolders(missing);
            // The folders may have changed meanwhile.
            if (std::exchange(self->m_checkFoldersAgain, false))
                self->checkMissingFolders();
        });
    });
}

void LibraryController::updateFolderWatch() {
    checkMissingFolders();
    // Listing a large library is slow, above all on network drives.
    const int request = ++m_folderWatchRequest;
    QThreadPool::globalInstance()->start([self = QPointer(this), folders = m_folders, request] {
        QStringList directories;
        for (const QString &path : folders) {
            directories.append(path);
            QDirIterator iterator(path, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (iterator.hasNext())
                directories.append(iterator.next());
        }
        QMetaObject::invokeMethod(qApp, [self, request, directories] {
            if (!self || self->m_folderWatchRequest != request)
                return;
            const QStringList watched = self->m_folderWatcher.directories();
            const QSet<QString> before(watched.cbegin(), watched.cend());
            const QSet<QString> now(directories.cbegin(), directories.cend());
            const QStringList gone = (before - now).values();
            const QStringList added = (now - before).values();
            if (!gone.isEmpty())
                self->m_folderWatcher.removePaths(gone);
            if (!added.isEmpty())
                self->m_folderWatcher.addPaths(added);
        });
    });
}

void LibraryController::startScan() {
    if (m_pendingScanPaths.isEmpty())
        return;
    m_activeScanGeneration = m_scanGeneration;
    m_activeScanPath = m_pendingScanPaths.takeFirst();
    m_fileBeingScanned.clear();
    m_scanProcess.setReadChannel(QProcess::StandardError);
    m_scanStalled.start();
    m_scanProcess.start(QCoreApplication::applicationFilePath(),
                        QStringList{"--scan-library", m_activeScanPath} + m_crashingFiles);
}

void LibraryController::loadLibraryCache() {
    const QString cachePath = libraryCacheFilePath();
    QFile file(cachePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isArray())
        return;

    // Folders can be removed while cached.
    const QVariantList saved = doc.toVariant().toList();
    QVariantList list = tracksInFolders(saved, m_folders);
    if (list.isEmpty()) {
        noteDepartedSongs(saved);
        return;
    }

    for (QVariant &item : list) {
        QVariantMap track = item.toMap();
        const QString path = track.value("filePath").toString();
        const QString custom = customArtwork(path);
        const QString cached = track.value("artworkUrl").toString();
        if (!custom.isEmpty())
            track.insert("artworkUrl", custom);
        else if (cached.startsWith("file:") && !QFileInfo::exists(QUrl(cached).toLocalFile()))
            track.remove("artworkUrl");
        item = track;
    }

    beginResetModel();
    m_tracks = list;
    rebuildVisibleRows();
    endResetModel();
    noteDepartedSongs(saved);
    emit tracksChanged();
    emit visibleTracksChanged();
}

void LibraryController::saveLibraryCache() {
    const QString cachePath = libraryCacheFilePath();
    QSaveFile file(cachePath);
    if (!file.open(QIODevice::WriteOnly))
        return;
    const QByteArray json = QJsonDocument::fromVariant(m_tracks).toJson(QJsonDocument::Compact);
    if (file.write(json) != json.size() || !file.commit())
        qWarning() << "[LIBRARY] Could not save the library cache:" << file.errorString();
}

bool LibraryController::checkAlbumsAndMoves() {
    SelfCheck check("Albums and moved songs");
    const auto song = [](const QString &path, const QString &title, const QString &artist, const QString &album,
                         const QString &albumArtist = {}, int seconds = 200) {
        return QVariantMap{{"filePath", path},           {"title", title},
                           {"artist", artist},           {"album", album},
                           {"albumArtist", albumArtist}, {"durationSeconds", seconds}};
    };
    const QHash<QString, QString> keys = albumKeys({
        song("/a/Hits/1.mp3", "One", "Ann", "Hits", "Ann"),
        song("/b/Hits/1.mp3", "Two", "Bob", "Hits", "Bob"),
        song("/c/Live/1.mp3", "Three", "Cat", "Live"),
        song("/c/Live/2.mp3", "Four", "Cat", "Live"),
        song("/d/Mix/CD1/1.mp3", "Five", "Dan", "Mix"),
        song("/d/Mix/Disc 2/1.mp3", "Six", "Eve", "Mix"),
        song("/e/Mix/1.mp3", "Seven", "Fay", "Mix"),
    });
    check.expect(keys.value("/a/Hits/1.mp3") != keys.value("/b/Hits/1.mp3"),
                 "keeps same-titled albums by different album artists apart");
    check.expect(keys.value("/c/Live/1.mp3") == keys.value("/c/Live/2.mp3"),
                 "groups an album whose songs share one artist");
    check.expect(keys.value("/d/Mix/CD1/1.mp3") == keys.value("/d/Mix/Disc 2/1.mp3"),
                 "keeps a multi-disc album in disc folders together");
    check.expect(keys.value("/d/Mix/CD1/1.mp3") != keys.value("/e/Mix/1.mp3"),
                 "keeps same-titled compilations in other folders apart");

    const QVariantList departed{song("/old/One.mp3", "One", "Ann", "Hits"), song("/old/Two.mp3", "Two", "Bob", "B"),
                                song("/old/Three.mp3", "Three", "Cat", "C")};
    const QVariantMap moved = movedSongs(departed, {song("/new/One.mp3", "one ", "ANN", "Hits", {}, 201),
                                                    song("/new/Two.mp3", "Two", "Bob", "B", {}, 260),
                                                    song("/new/Three.mp3", "Three", "Cat", "C"),
                                                    song("/new/Three copy.mp3", "Three", "Cat", "C")});
    check.expect(moved.value("/old/One.mp3") == "/new/One.mp3", "follows a moved song");
    check.expect(!moved.contains("/old/Two.mp3"), "leaves a song of another length alone");
    check.expect(!moved.contains("/old/Three.mp3"), "leaves a song with two matches alone");
    check.expect(sameSongs({song("/a/One.mp3", "One", "Ann", "Hits")}, {song("/b/One.mp3", "One", "Ann", "Hits")})
                     .contains("/a/One.mp3"),
                 "notices a deleted song still has a copy");
    return check.passed();
}
