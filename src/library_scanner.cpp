#include "library_scanner.h"

#include "app_paths.h"
#include "audio_metadata.h"

#include <QDir>
#include <QDirIterator>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <iostream>
#include <sstream>

namespace {
QHash<QString, TrackInfo> cachedTracks() {
    QFile cacheFile(libraryCacheFilePath());
    if (!cacheFile.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(cacheFile.readAll());
    if (!doc.isArray())
        return {};
    const QVariantList list = doc.toVariant().toList();
    QHash<QString, TrackInfo> tracks;
    tracks.reserve(list.size());
    for (const QVariant &item : list) {
        // Saved before album artists were read, so read once more.
        if (!item.toMap().contains("albumArtist"))
            continue;
        const TrackInfo info = TrackInfo::fromMap(item.toMap());
        if (!info.filePath.isEmpty())
            tracks.insert(info.filePath, info);
    }
    return tracks;
}

QString folderCover(const QString &folderPath) {
    const QDir trackFolder(folderPath);
    const QStringList covers = {"cover.jpg",  "cover.jpeg", "cover.png", "folder.jpg",
                                "folder.png", "front.jpg",  "front.png"};
    for (const QString &name : covers) {
        const QString candidate = trackFolder.filePath(name);
        if (!QFileInfo::exists(candidate))
            continue;
        const QString cover = saveFolderArtwork(candidate, 512);
        return cover.isEmpty() ? QUrl::fromLocalFile(candidate).toString() : cover;
    }
    return {};
}
} // namespace

QVariantList scanTracks(const QString &folder, const QStringList &skipped) {
    static const QSet<QString> suffixes = {"aac", "aiff", "alac", "flac", "m4a", "mp3", "ogg", "opus", "wav", "wma"};
    QList<TrackInfo> trackList;
    QHash<QString, QString> artworkByFolder;
    const QHash<QString, TrackInfo> cached = cachedTracks();
    // Every entry, so a slow drive full of other files still shows progress.
    QDirIterator iterator(folder, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    QElapsedTimer sinceSign;
    sinceSign.start();

    while (iterator.hasNext()) {
        const QString filePath = iterator.next();
        if (sinceSign.elapsed() >= 1000) {
            std::cerr << '\n';
            sinceSign.start();
        }
        const QFileInfo fileInfo(filePath);
        if (!suffixes.contains(fileInfo.suffix().toLower()) || !fileInfo.isFile())
            continue;
        if (fileInfo.fileName().startsWith('.') || fileInfo.isHidden() || skipped.contains(filePath)) {
            continue;
        }

        const QString folderPath = fileInfo.absolutePath();
        if (!artworkByFolder.contains(folderPath))
            artworkByFolder.insert(folderPath, folderCover(folderPath));

        const qint64 fileSize = fileInfo.size();
        const qint64 lastModified = fileInfo.lastModified().toMSecsSinceEpoch();

        TrackInfo track;
        auto it = cached.constFind(filePath);
        if (it != cached.constEnd() && it->fileSize == fileSize && it->lastModified == lastModified &&
            it->lyricsFilesModified == lyricsFilesModified(fileInfo)) {
            track = it.value();
        } else {
            std::cerr << kScanReading << filePath.toUtf8().constData() << '\n';
            track = readTrackInfo(filePath);
            // Nothing is open, so a crash on the next cover isn't blamed on this song.
            std::cerr << kScanReading << '\n';
            track.fileSize = fileSize;
            track.lastModified = lastModified;
        }

        // Cached details may hold a removed folder cover.
        track.artworkUrl = artworkByFolder.value(folderPath);
        trackList.append(track);
    }

    std::sort(trackList.begin(), trackList.end(), [](const TrackInfo &a, const TrackInfo &b) {
        return QString::compare(a.title, b.title, Qt::CaseInsensitive) < 0;
    });

    QVariantList result;
    result.reserve(trackList.size());
    for (const auto &track : trackList) {
        result.append(track.toMap());
    }
    return result;
}

bool scanSelfCheck() {
    QTemporaryDir folder;
    QFile track(folder.filePath("CassetteCat Check.wav"));
    QFile dotTrack(folder.filePath(".trashed-12345.wav"));

    if (!folder.isValid() || !track.open(QIODevice::WriteOnly) || !dotTrack.open(QIODevice::WriteOnly)) {
        return false;
    }

    QByteArray wav;
    QDataStream stream(&wav, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(38);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    stream.writeRawData("data", 4);
    stream << quint32(2) << quint16(0);
    track.write(wav);
    track.close();
    dotTrack.close();

    QDir(folder.path()).mkdir("Not a song.mp3");
    std::ostringstream said;
    std::streambuf *const errors = std::cerr.rdbuf(said.rdbuf());
    const QVariantList tracks = scanTracks(folder.path());
    std::cerr.rdbuf(errors);
    const QString signs = QString::fromStdString(said.str());
    if (!signs.contains(kScanReading + track.fileName()) ||
        !signs.trimmed().endsWith(QString(kScanReading).trimmed())) {
        return false;
    }
    if (tracks.size() != 1 || !scanTracks(folder.path(), {track.fileName()}).isEmpty()) {
        return false;
    }

    const QVariantMap trackMap = tracks.first().toMap();
    if (trackMap.value("title").toString() != "CassetteCat Check" ||
        trackMap.value("fileName").toString() != "CassetteCat Check.wav") {
        return false;
    }

    QFile playlistFile(folder.filePath("playlist.m3u"));
    if (!playlistFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    QTextStream out(&playlistFile);
    out << "#EXTM3U\n";
    out << "#EXTINF:120,Sample Artist - Sample Title\n";
    out << "CassetteCat Check.wav\n";
    out << "#EXTINF:0,Online Stream\n";
    out << "https://example.com/live\n";
    out.flush();
    playlistFile.close();

    const QVariantList parsed = parseM3uPlaylist(playlistFile.fileName());
    if (parsed.size() != 2) {
        return false;
    }
    const QVariantMap localTrack = parsed.at(0).toMap();
    if (localTrack.value("title").toString() != "Sample Title" ||
        localTrack.value("artist").toString() != "Sample Artist") {
        return false;
    }
    const QVariantMap streamTrack = parsed.at(1).toMap();
    if (streamTrack.value("format").toString() != "STREAM" ||
        streamTrack.value("title").toString() != "Online Stream") {
        return false;
    }

    return true;
}
