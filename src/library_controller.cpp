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

// A custom cover whose image was deleted is ignored so the track falls back to its own artwork.
QString customArtwork(const QString &filePath) {
    const QString custom = SettingsController::globalValue("artwork/custom/" + filePath).toString();
    const QString local = custom.startsWith("file:") ? QUrl(custom).toLocalFile() : custom;
    return !custom.isEmpty() && QFileInfo::exists(local) ? custom : QString();
}

// Adds a trailing separator so a folder does not also match siblings that share its name as a prefix.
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

// Matches saved queue, history, and playlist entries, which may be file URLs or differently separated paths.
QString pathKey(QString path) {
    path = path.trimmed();
    if (path.isEmpty() || path.startsWith('#'))
        return {};
    if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
        path = QUrl(path).toLocalFile();
    return normalizedPath(path);
}

// Favorites are stored under the lowercased path QML's toggleFavorite() writes, or under the raw path.
QString favoriteKey(const QString &path) {
    return pathKey(path).toLower();
}

// Same identity the QML queue uses to treat one song in several files as a single entry.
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
    // A listening record splits each listen's artists several times, and the expression is the slow part.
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
    // Sorting compares each name many times, and the expressions above are the slow part, so each key is made once.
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

// Case-, accent- and punctuation-insensitive; apostrophes are dropped so "don't" matches "dont".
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
        m_songTitlesByArtist.clear();
        m_foldedTexts.clear();
        m_lyricsRead = false;
        ++m_lyricsRevision;
        emit lyricsChanged();
    });
    // Edits come in batches, and writing a large library takes a moment.
    m_cacheSave.setSingleShot(true);
    m_cacheSave.setInterval(2000);
    connect(&m_cacheSave, &QTimer::timeout, this, &LibraryController::saveLibraryCache);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        if (m_cacheSave.isActive())
            saveLibraryCache();
    });
    connect(&m_folderWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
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
        // A file that's only slow isn't left out of the next scan.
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
                // One damaged file mustn't keep the rest of its folder out of the library.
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

    loadLibraryCache();

    if (!savedFolders.isEmpty()) {
        // Read ahead, so the first song played or page opened doesn't wait for years of listens.
        QThreadPool::globalInstance()->start([] { preloadListeningLog(); });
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
        // A folder that didn't change, or couldn't be read, such as one on an unplugged drive, keeps the songs it had.
        const QVariantList found =
            m_scannedTracks.contains(folder) ? m_scannedTracks.value(folder) : tracksInFolders(m_tracks, {folder});
        for (const QVariant &value : found) {
            QVariantMap track = value.toMap();
            const QString path = track.value("filePath").toString();
            if (path.isEmpty() || seenPaths.contains(path))
                continue;
            seenPaths.insert(path);
            // A folder inside another may keep its songs while the scan of the outer one just read them again.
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
    // A scan usually finds what the cache already restored; announcing it anyway rebuilt every page.
    if (tracks == m_tracks)
        return;

    beginResetModel();
    m_tracks = tracks;
    rebuildVisibleRows();
    endResetModel();
    saveLibraryCache();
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
        searched.setSearchFilter(query, "ALL", {}, false);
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
    library.setLibraryFilter({}, "ALL", {}, "album", true, {}, false);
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

    library.setLibraryFilter({}, "ALL", {}, "title", true, {"C:/Music/hidden"}, true);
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
    library.setLibraryFilter({}, "FAVORITES", {{"c:/music/keep.flac", true}}, "title", true, {"C:/Music/hidden"}, true);
    check.expect(library.visibleTrackCount() == 1, "matches favourites whatever the path's case");

    library.setSearchFilter({}, "FLAC", {}, false);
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
    // Windows paths ignore case, so the lowercase folder is excluded there too.
#ifdef Q_OS_WIN
    const int outsideLive = 1;
#else
    const int outsideLive = 2;
#endif
    for (const QString &folder : {QString("/Music/Live"), QString("/Music/Live/")}) {
        library.setSearchFilter({}, "ALL", {folder}, false);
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
    library.setSearchFilter({}, "ALL", {"/"}, false);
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
    // Keeps the folders and songs set here out of the real library.
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir music;
    // A name in another script than the system's, with a "file" for the scan to find by its extension.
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
    // Half a second of 8 kHz mono silence is enough for TagLib to accept the file.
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
                    {"artist", "Ann"},
                    {"genre", "Jazz"},
                    {"year", 2001},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/close.flac"},
                    {"artist", "Ann & Bo"},
                    {"genre", "Jazz; Soul"},
                    {"year", 2003},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/far.flac"},
                    {"artist", "Cy"},
                    {"genre", "Metal"},
                    {"year", 1980},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/also.flac"},
                    {"artist", "Ann"},
                    {"genre", "Jazz"},
                    {"year", 2001},
                    {"durationSeconds", 180}},
        QVariantMap{{"filePath", "/m/played.flac"},
                    {"artist", "Ann"},
                    {"genre", "Jazz"},
                    {"year", 2001},
                    {"durationSeconds", 180}},
    };
    mixLibrary.m_trackCount = int(mixLibrary.m_tracks.size());
    const QVariantMap seed = mixLibrary.m_tracks.first().toMap();
    const QVariantList mix = mixLibrary.similarTracks(seed, {"/m/played.flac"}, 10, {}, {}, seed);
    check.expect(mix.size() == 3, "leaves out songs already in the queue");
    check.expect(mix.value(0).toMap().value("artist") != "Ann", "doesn't follow the seed with the same artist");
    const QVariantList alike =
        mixLibrary.similarTracks(seed, {}, 10, {}, {}, seed, {}, {{"/m/far.flac", 0.9}, {"/m/also.flac", 0.5}});
    check.expect(alike.value(0).toMap().value("filePath") == "/m/far.flac",
                 "puts the server's sounds-alike picks first");
    return check.passed();
}

QString LibraryController::localPath(const QUrl &url) const {
    return url.toLocalFile();
}

namespace {
// The file's name without its extension, as a phone often holds the same song in another format.
QString songFileName(const QString &path) {
    return QFileInfo(path).completeBaseName().toLower();
}

// How many names the two paths share counting back from the song: its own, its album folder's, and so on.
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

// 0 when the song isn't the one the playlist names. Names like "01.mp3" are common, so a file name alone counts only
// when the playlist gives no title to check it against.
int playlistMatchScore(const QVariantMap &entry, const QVariantMap &track) {
    const bool sameSong = LibraryController::matchKey(entry) == LibraryController::matchKey(track);
    const QString path = QDir::fromNativeSeparators(track.value("filePath").toString());
    const int shared = sharedPathEnd(entry.value("filePath").toString(), path);
    const QString title = entry.value("title").toString();
    const bool sameTitle = title.compare(track.value("title").toString().trimmed(), Qt::CaseInsensitive) == 0;
    const int sharedNeeded = title.isEmpty() ? 1 : sameTitle ? 2 : 3;
    if (!sameSong && shared < sharedNeeded)
        return 0;
    // A copy on an unplugged drive is picked only when there's no other.
    return (sameSong ? 1000 : 0) + (QFileInfo::exists(path) ? 500 : 0) + shared;
}
} // namespace

// A playlist made on a phone or another computer names files by their place there, so those songs are found in the
// library by the end of their path, or by title and artist.
QVariantList LibraryController::parseM3u(const QString &filePath) const {
    QVariantList entries = parseM3uPlaylist(filePath);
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
        // Anything the player can decode, so audio in a video container plays too; images and text are skipped.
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
    // An accented letter is sorted with its plain one, so É is filed under E.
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
    // Asked for each artist whose name others share as their photos load, so the whole library is gone through once.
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
    // Shuffle first so tracks with equal play counts do not always appear in library order.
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
                // From the file, as a scan can put the new tags in the library before this is done.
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
        // On the main thread, where lyrics are chosen, so a choice made meanwhile isn't overwritten.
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
    // One at a time, so two changes to the same file can't meet.
    m_fileChanges.setMaxThreadCount(1);
    // finish can hold a QML callback, so it's moved on to the main thread rather than left to end on this one.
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
        // A scan still running would otherwise bring it back.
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
    // Opening every file of a large library takes seconds, which would freeze the window.
    const int count = ++m_missingArtworkCount;
    QThreadPool::globalInstance()->start([self = QPointer(this), filePaths, count] {
        const auto missing = std::count_if(filePaths.cbegin(), filePaths.cend(),
                                           [](const QString &path) { return !::hasEmbeddedArtwork(path); });
        QMetaObject::invokeMethod(qApp, [self, missing, count] {
            // A count asked for since then is the one that's up to date.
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

// Puts songs' new details in the library, with the covers and chosen lyrics they had.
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

// Picks for Autoplay and Instant Mix, drawn by weight: songs often played around the seed count most, then the
// same or a shared artist, shared genres, a release within five years, favourites and play counts. Songs the server
// says sound alike come first.
QVariantList LibraryController::similarTracks(const QVariantMap &seed, const QStringList &excludePaths, int limit,
                                              const QVariantMap &favorites, const QVariantMap &playCounts,
                                              const QVariantMap &previous, const QVariantList &serverTracks,
                                              const QVariantMap &soundsAlike) const {
    static const QRegularExpression genreSeparator(QStringLiteral("\\s*[,;/]\\s*"));
    const auto genres = [](const QVariantMap &track) {
        QSet<QString> result;
        for (const QString &genre : track.value("genre").toString().toLower().split(genreSeparator, Qt::SkipEmptyParts))
            result.insert(genre.trimmed());
        return result;
    };
    const auto artists = [](const QVariantMap &track) {
        QSet<QString> result;
        for (const QString &artist : splitArtists(track.value("artist").toString()))
            result.insert(artist.toLower());
        return result;
    };
    const QSet<QString> seedGenres = genres(seed);
    const QSet<QString> seedArtists = artists(seed);
    const QString seedArtist = seed.value("artist").toString();
    const int seedYear = seed.value("year").toInt();
    QSet<QString> excluded{pathKey(seed.value("filePath").toString())};
    for (const QString &path : excludePaths)
        excluded.insert(pathKey(path));
    const auto [playedTogether, playedRecently] = listeningAround(seed);
    const QSet<QString> liked = likedKeys(favorites);

    // The phone's weights, so a mix from the same song feels alike on both.
    QList<QPair<double, QVariantMap>> keyed;
    for (const QVariant &value : playbackTracks() + serverTracks) {
        const QVariantMap track = value.toMap();
        const QString path = track.value("filePath").toString();
        if (excluded.contains(pathKey(path)))
            continue;
        double weight = 1;
        if (!seedArtist.isEmpty() && track.value("artist").toString().compare(seedArtist, Qt::CaseInsensitive) == 0)
            weight += 4;
        else if (artists(track).intersects(seedArtists))
            weight += 2.5;
        const QSet<QString> trackGenres = genres(track);
        const auto related = [&] {
            for (const QString &genre : trackGenres)
                for (const QString &seedGenre : seedGenres)
                    if (genre.contains(seedGenre) || seedGenre.contains(genre))
                        return true;
            return false;
        };
        if (trackGenres.intersects(seedGenres))
            weight += 2;
        else if (related())
            weight += 1;
        const int year = track.value("year").toInt();
        if (seedYear > 0 && year > 0 && qAbs(seedYear - year) <= 5)
            weight += 1;
        if (liked.contains(favoriteKey(path)))
            weight += 1.5;
        // Closer sounds-alike matches tend to come first, a close one counting about as much as the same artist.
        weight += 4 * soundsAlike.value(path).toDouble();
        weight += std::log(playCounts.value(path).toDouble() + 1);
        const QString key = matchKey(track);
        weight += 3 * std::log(playedTogether.value(key) + 1.0);
        // Pushed down rather than left out, so a small library still has something to play.
        if (playedRecently.contains(key))
            weight *= 0.2;
        // A weighted draw: heavier songs tend to come first, and each mix comes out a little different. Songs the
        // server says sound alike come before the rest, as its picks are the best guess there is.
        const double draw = std::pow(QRandomGenerator::global()->generateDouble(), 1 / weight);
        keyed.append({soundsAlike.contains(path) ? draw + 1 : draw, track});
    }
    std::sort(keyed.begin(), keyed.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

    // The same artist twice in a row only when no one else is left, counting each artist of a collaboration.
    QVariantList result;
    QSet<QString> lastArtists = artists(previous);
    while (result.size() < limit && !keyed.isEmpty()) {
        qsizetype pick = 0;
        while (pick < keyed.size() && artists(keyed[pick].second).intersects(lastArtists))
            ++pick;
        if (pick == keyed.size())
            pick = 0;
        lastArtists = artists(keyed[pick].second);
        result.append(keyed.takeAt(pick).second);
    }
    return result;
}

namespace {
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

// A song's folder and the name shown for it; songs at the top of a drive go under Music.
std::pair<QString, QString> folderOf(const QString &path) {
    const int slash = path.lastIndexOf('/');
    const QString folderPath = slash < 0 ? QString("Music") : path.left(slash);
    const QString folderName = folderPath.section('/', -1);
    return {folderPath, folderName.isEmpty() ? QString("Music") : folderName};
}

// Sorted here, with each group's place in name order as "rank", so the pages can order them by comparing numbers
// instead of calling back for every pair of names.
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
    // Kept until the tracks change, since the Library and Search pages ask for them each time they open.
    if (!m_catalogGroups.isEmpty())
        return m_catalogGroups;
    QHash<QString, QVariantMap> artists;
    QHash<QString, QVariantMap> albums;
    QHash<QString, QVariantMap> genres;
    QHash<QString, QVariantMap> folders;
    FormatCounts formats;
    for (const QVariant &value : m_tracks) {
        const QVariantMap track = value.toMap();
        if (!isAvailable(track))
            continue;
        formats.add(track.value("format").toString().toUpper());
        for (const QString &artist : splitArtists(track.value("artist").toString()))
            addToGroup(artists, artist, track, {{"name", artist}});
        const QString album =
            track.value("album").toString().isEmpty() ? QString("Unknown Album") : track.value("album").toString();
        addToGroup(albums, album, track, {{"name", album}});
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

QVariantList LibraryController::visibleTracks() const {
    QVariantList tracks;
    tracks.reserve(m_visibleRows.size());
    for (int row : m_visibleRows)
        tracks.append(m_tracks.at(row));
    return tracks;
}

void LibraryController::setLibraryFilter(const QString &query, const QString &filter, const QVariantMap &favorites,
                                         const QString &sortMetric, bool ascending, const QVariantList &excludedFolders,
                                         bool ignoreShortClips) {
    setFilter(query, filter, true, filter == "FAVORITES", favorites, sortMetric, ascending, excludedFolders,
              ignoreShortClips);
}

void LibraryController::setSearchFilter(const QString &query, const QString &format,
                                        const QVariantList &excludedFolders, bool ignoreShortClips) {
    setFilter(query, format, false, false, {}, {}, true, excludedFolders, ignoreShortClips);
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
    // Every saved lyrics file is read, which took over half a second on the interface thread.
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
    // A leading space lets a word be matched from its start with a single contains().
    for (const QString &line : lines)
        song.folded.append(' ' + foldedForSearch(line));
    return song;
}

void LibraryController::addLyrics(const QString &key, const QString &text) {
    const QStringList lines = sungLines(text);
    // An index being built may have read this song already; a new revision makes it start again.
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
                                  const QVariantList &excludedFolders, bool ignoreShortClips) {
    QStringList folders;
    folders.reserve(excludedFolders.size());
    for (const QVariant &value : excludedFolders) {
        if (!value.toString().isEmpty())
            folders.append(folderPrefix(value.toString()));
    }
    QSet<QString> favoritePaths = likedKeys(favorites);

    const bool sortChanged = m_sortMetric != sortMetric || m_sortAscending != ascending;
    const bool availabilityChanged = m_excludedFolders != folders || m_ignoreShortClips != ignoreShortClips;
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
    m_ignoreShortClips = ignoreShortClips;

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

bool LibraryController::isAvailable(const QVariantMap &track) const {
    const QString filePath = track.value("filePath").toString();
    if (filePath.isEmpty())
        return false;
    if (m_ignoreShortClips) {
        const int duration = track.value("durationSeconds").toInt();
        if (duration > 0 && duration < 30)
            return false;
    }

    const QString path = normalizedPath(filePath);
    for (const QString &folder : m_excludedFolders) {
        if (path.startsWith(folder))
            return false;
    }
    return true;
}

namespace {
constexpr const char *kSearchFields[] = {"title", "fileName", "artist", "album"};

// The FLAC filter also takes the other lossless formats unless it's strict.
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
        // A search for symbols alone, such as "!!!", has nothing left once folded.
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
    // A song without a disc number counts as on the first, and one without a track number goes last on its disc.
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
            const int result = compareTracks(m_tracks.at(left).toMap(), m_tracks.at(right).toMap(), m_sortMetric);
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
    // A folder that isn't there now, such as one on an unplugged drive, stays until it's removed in Settings.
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
            beginResetModel();
            m_tracks = retained;
            rebuildVisibleRows();
            endResetModel();
            saveLibraryCache();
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

void LibraryController::rescanChangedFolders() {
    // A scan under way finishes first, or files that keep arriving would restart it for ever.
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

void LibraryController::updateFolderWatch() {
    // Listing a large library's folders takes a while, above all on a network drive.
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

    // Folders can be removed while tracks are cached, so only tracks inside a current folder are restored.
    QVariantList list = tracksInFolders(doc.toVariant().toList(), m_folders);
    if (list.isEmpty())
        return;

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
