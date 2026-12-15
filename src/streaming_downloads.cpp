#include "streaming.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QTemporaryDir>

#include <memory>

namespace {

// Server ids can hold characters a file name can't, so a downloaded song is named by its server and a hash of its id.
QString downloadStem(const QString &filePath) {
    const qsizetype colon = filePath.indexOf(':');
    const QString source = filePath.left(colon);
    if (colon <= 0 || (source != u"subsonic" && source != u"jellyfin"))
        return {};
    return source + '-' +
           QString::fromLatin1(
               QCryptographicHash::hash(filePath.mid(colon + 1).toUtf8(), QCryptographicHash::Sha1).toHex().left(24));
}

QString extensionFor(const QString &contentType) {
    static const QHash<QString, QString> extensions{
        {"audio/mpeg", "mp3"},  {"audio/flac", "flac"}, {"audio/x-flac", "flac"}, {"audio/mp4", "m4a"},
        {"audio/aac", "aac"},   {"audio/ogg", "ogg"},   {"audio/opus", "opus"},   {"audio/wav", "wav"},
        {"audio/x-wav", "wav"}, {"audio/x-m4a", "m4a"}, {"audio/x-aac", "aac"}};
    return extensions.value(contentType.section(';', 0, 0).trimmed().toLower(), QStringLiteral("audio"));
}

bool isMetered() {
    return QNetworkInformation::instance() && QNetworkInformation::instance()->isMetered();
}

} // namespace

QString StreamingController::downloadsDir() const {
    return QFileInfo(m_settingsPath).absoluteDir().filePath(QStringLiteral("downloads"));
}

QString StreamingController::downloadedFile(const QString &filePath) const {
    const QString stem = downloadStem(filePath);
    return stem.isEmpty() ? QString() : downloadedFiles().value(stem);
}

// Finished downloads by name stem, listed once for callers that look up many songs.
QHash<QString, QString> StreamingController::downloadedFiles() const {
    QHash<QString, QString> files;
    const QDir dir(downloadsDir());
    for (const QFileInfo &entry : dir.entryInfoList(QDir::Files)) {
        if (entry.suffix() != u"part" && !m_staleDownloads.contains(entry.fileName()))
            files.insert(entry.completeBaseName(), entry.filePath());
    }
    return files;
}

QString StreamingController::downloadsHeldBy() const {
    if (blackoutEnabled())
        return tr("Waiting while Offline Blackout Mode is on");
    if (isMetered())
        return tr("Waiting for a connection that isn't metered");
    return {};
}

void StreamingController::syncDownloads(const QStringList &filePaths, qint64 limitBytes, int kbps) {
    QStringList wanted;
    QSet<QString> seen;
    for (const QString &path : filePaths) {
        if (!downloadStem(path).isEmpty() && !seen.contains(path)) {
            seen.insert(path);
            wanted.append(path);
        }
    }
    // Songs that missed out may fit once the space, quality or wanted songs change.
    if (limitBytes != m_downloadLimit || kbps != m_downloadKbps || m_downloadWanted != wanted)
        m_downloadSkipped.clear();
    m_downloadFailed.clear();
    m_downloadWanted = wanted;
    m_downloadLimit = limitBytes;
    m_downloadKbps = kbps;
    planDownloads();
    downloadNext();
}

// Walks the wanted songs from the most wanted, keeping the downloaded ones that fit and queueing the missing ones,
// until the space runs out. Everything after that point is deleted, along with songs no longer wanted.
void StreamingController::planDownloads() {
    QDir dir(downloadsDir());
    if (!m_downloadWanted.isEmpty())
        dir.mkpath(QStringLiteral("."));
    QSet<QString> keep;
    qint64 used = 0;
    bool full = m_downloadLimit <= 0;
    m_downloadQueue.clear();
    QHash<QString, QString> files = downloadedFiles();
    for (const QString &name : std::as_const(m_setAsideDownloads)) {
        if (dir.exists(name))
            files.insert(QFileInfo(name).completeBaseName(), dir.filePath(name));
    }
    bool staleChanged = false;
    for (const QString &path : std::as_const(m_downloadWanted)) {
        if (full)
            break;
        const QString file = files.value(downloadStem(path));
        if (file.isEmpty()) {
            if (!m_downloadSkipped.contains(path) && !m_downloadFailed.contains(path))
                m_downloadQueue.append(path);
            continue;
        }
        const qint64 size = QFileInfo(file).size();
        if (used + size > m_downloadLimit) {
            // A song that doesn't fit in the space left is skipped for this session, rather than fetched and
            // deleted again at each plan.
            m_downloadSkipped.insert(path);
            full = true;
            continue;
        }
        used += size;
        const QString name = QFileInfo(file).fileName();
        keep.insert(name);
        if (m_setAsideDownloads.remove(name))
            staleChanged |= m_staleDownloads.remove(name);
    }
    if (m_download) {
        if (m_downloadQueue.contains(m_downloadPath))
            m_downloadQueue.removeAll(m_downloadPath);
        else
            stopDownload();
    }
    const QString partName = downloadStem(m_downloadPath) + ".part";
    for (const QFileInfo &entry : dir.entryInfoList(QDir::Files)) {
        if (keep.contains(entry.fileName()) || (m_download && entry.fileName() == partName))
            continue;
        if (QFile::remove(entry.filePath())) {
            m_setAsideDownloads.remove(entry.fileName());
            staleChanged |= m_staleDownloads.remove(entry.fileName());
        } else if (entry.suffix() != u"part" && !m_staleDownloads.contains(entry.fileName())) {
            // Let go but still on disk, such as the song playing: it goes at a later plan unless it's wanted again.
            m_staleDownloads.insert(entry.fileName());
            m_setAsideDownloads.insert(entry.fileName());
            staleChanged = true;
        }
    }
    if (staleChanged)
        saveStaleDownloads();
    countDownloads();
}

void StreamingController::countDownloads() {
    int count = 0;
    qint64 bytes = 0;
    for (const QFileInfo &entry : QDir(downloadsDir()).entryInfoList(QDir::Files)) {
        if (entry.suffix() != u"part" && !m_staleDownloads.contains(entry.fileName())) {
            ++count;
            bytes += entry.size();
        }
    }
    m_downloadedCount = count;
    m_downloadedBytes = bytes;
    emit downloadsChanged();
}

void StreamingController::stopDownload() {
    m_download->setProperty("stopped", true);
    m_download->abort();
}

void StreamingController::downloadNext() {
    // Going metered stops the song in progress too; planning puts it back in the queue for later.
    if (m_download && !downloadsHeldBy().isEmpty())
        stopDownload();
    QString path;
    QUrl url;
    while (!m_download && url.isEmpty() && !m_downloadQueue.isEmpty() && downloadsHeldBy().isEmpty()) {
        path = m_downloadQueue.takeFirst();
        const qsizetype colon = path.indexOf(':');
        url = serverSource(path.left(colon), path.mid(colon + 1), m_downloadKbps);
    }
    if (url.isEmpty()) {
        emit downloadsChanged();
        return;
    }
    const QDir dir(downloadsDir());
    const QString stem = downloadStem(path);
    auto part = std::make_shared<QFile>(dir.filePath(stem + ".part"));
    if (!part->open(QIODevice::WriteOnly)) {
        m_downloadFailed.insert(path);
        m_downloadQueue.clear();
        emit downloadsChanged();
        return;
    }
    QNetworkRequest request(url);
    // Times out only when no data arrives for this long, so a large song on a slow connection still finishes.
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request), false, false);
    m_download = reply;
    m_downloadPath = path;
    // A short write would leave a song that looks whole but is cut off.
    const auto write = [part](const QByteArray &data) { return part->write(data) == data.size(); };
    connect(reply, &QNetworkReply::readyRead, reply, [this, reply, part, path, write] {
        // A full disk, or a song bigger than all the space, isn't tried again until something changes. Lower songs
        // are only let go once this one is whole, so it's measured against all the space.
        if (!write(reply->readAll()) || part->size() > m_downloadLimit) {
            m_downloadSkipped.insert(path);
            reply->abort();
        }
    });
    // Queued, as abort() can finish a reply at once, in the middle of planning what to keep.
    connect(
        reply, &QNetworkReply::finished, this,
        [this, reply, part, dir, stem, path, write] {
            const bool written = write(reply->readAll()) && part->flush();
            part->close();
            const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
            // A server answering with a sign-in or error page instead of the song.
            const bool document = type.startsWith(u"text/") || type.contains(u"json") || type.contains(u"xml");
            const bool ok = written && reply->error() == QNetworkReply::NoError &&
                            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
                            part->size() > 0 && !document;
            const QString name = stem + '.' + extensionFor(type);
            // An old file set aside under this name goes first, now that it may no longer be in use.
            if (ok && m_staleDownloads.contains(name) && QFile::remove(dir.filePath(name)) &&
                m_staleDownloads.remove(name))
                saveStaleDownloads();
            const bool installed = ok && part->rename(dir.filePath(name));
            if (!installed)
                part->remove();
            // The old file under this name has gone at last, and this one is the song wanted now.
            else if (m_staleDownloads.remove(name))
                saveStaleDownloads();
            m_setAsideDownloads.remove(name);
            // A failed song waits for the next sync instead of being asked for again at once, ahead of the rest. One
            // stopped here, by planning or a metered connection, is simply queued again.
            if (!installed && !reply->property("stopped").toBool())
                m_downloadFailed.insert(path);
            m_download = nullptr;
            m_downloadPath.clear();
            planDownloads();
            downloadNext();
        },
        Qt::QueuedConnection);
    emit downloadsChanged();
}

QNetworkReply *StreamingController::openForSpeaker(const QString &source, const QString &remoteId, bool transcode,
                                                   const QByteArray &range) {
    const int limit = streamLimitKbps();
    const QUrl url = serverSource(source, remoteId, transcode ? (limit > 0 ? limit : 320) : 0);
    if (url.isEmpty())
        return nullptr;
    // No transfer timeout: a paused speaker stops reading for as long as it likes, and its leaving aborts the reply.
    QNetworkRequest request(url);
    // A range counts bytes of the original file, which don't line up with the transcoded stream.
    if (!range.isEmpty() && !transcode)
        request.setRawHeader("Range", range);
    return trackReply(m_net->get(request), false, false);
}

// Kept across restarts, as the file can still be there and would otherwise be taken for the new server's song.
void StreamingController::saveStaleDownloads() {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (m_staleDownloads.isEmpty())
        settings.remove("stream/staleDownloads");
    else
        settings.setValue("stream/staleDownloads", QStringList(m_staleDownloads.cbegin(), m_staleDownloads.cend()));
}

// Offline Blackout keeps only the server songs that can still play.
QVariantList StreamingController::downloadedTracks() const {
    QVariantList kept;
    const QHash<QString, QString> files = downloadedFiles();
    for (const QVariant &track : m_remoteTracks) {
        if (files.contains(downloadStem(track.toMap().value("filePath").toString())))
            kept.append(track);
    }
    return kept;
}

// Downloads are named by the server's song id, which a different server can reuse for another song.
void StreamingController::removeProviderDownloads(const QString &prefix) {
    const auto fromProvider = [&prefix](const QString &path) { return path.startsWith(prefix); };
    m_downloadWanted.removeIf(fromProvider);
    m_downloadQueue.removeIf(fromProvider);
    if (m_download && fromProvider(m_downloadPath))
        stopDownload();
    // A file that can't go yet, such as one still playing, is never used again and is retried at the next plan.
    QDir dir(downloadsDir());
    for (const QString &name : dir.entryList({prefix.chopped(1) + "-*"}, QDir::Files)) {
        m_setAsideDownloads.remove(name);
        if (dir.remove(name))
            m_staleDownloads.remove(name);
        else
            m_staleDownloads.insert(name);
    }
    saveStaleDownloads();
    countDownloads();
}

void StreamingController::removeDownloads() {
    m_downloadWanted.clear();
    m_downloadQueue.clear();
    m_downloadSkipped.clear();
    m_downloadFailed.clear();
    m_setAsideDownloads.clear();
    if (m_download)
        stopDownload();
    QDir dir(downloadsDir());
    if (!dir.removeRecursively()) {
        // Left by a file still in use, such as the song playing; it's never used again and goes at the next plan.
        for (const QString &name : dir.entryList(QDir::Files))
            m_staleDownloads.insert(name);
        saveStaleDownloads();
    }
    countDownloads();
}

namespace streaming {

bool runDownloadSelfChecks() {
    bool passed = true;
    const auto check = [&passed](bool ok, const char *name) {
        if (!ok) {
            qWarning("[STREAMING] self-check failed: %s", name);
            passed = false;
        }
    };
    QTemporaryDir dir;
    StreamingController controller(dir.filePath("settings.ini"));
    QDir(dir.path()).mkpath("downloads");
    const auto place = [&](const QString &filePath, int bytes) {
        QFile file(dir.filePath("downloads/" + downloadStem(filePath) + ".mp3"));
        return file.open(QIODevice::WriteOnly) && file.write(QByteArray(bytes, 'x')) == bytes;
    };
    check(place("subsonic:a", 100) && place("subsonic:b", 100) && place("subsonic:c", 100) &&
              place("jellyfin:old", 100),
          "downloads-placed");
    controller.syncDownloads({"subsonic:a", "subsonic:b", "subsonic:c", "file:local"}, 250, 0);
    check(controller.downloadedCount() == 2 && controller.downloadedBytes() == 200, "downloads-keep-what-fits");
    check(controller.streamSourceFor("subsonic", "a").isLocalFile(), "downloads-play-from-disk");
    check(controller.streamSourceFor("subsonic", "c").isEmpty(), "downloads-drop-past-limit");
    check(controller.downloadsWaiting() == 0, "downloads-queue-nothing-past-limit");
    {
        // Held open as a playing song would be. Only Windows refuses to delete it, so elsewhere this is skipped.
        QFile held(dir.filePath("downloads/" + downloadStem("subsonic:b") + ".mp3"));
        check(held.open(QIODevice::ReadOnly), "downloads-held-open");
        controller.syncDownloads({"subsonic:a", "file:local"}, 250, 0);
        if (held.exists()) {
            check(controller.streamSourceFor("subsonic", "b").isEmpty() && controller.downloadedCount() == 1,
                  "downloads-set-aside-unused");
            controller.syncDownloads({"subsonic:a", "subsonic:b"}, 250, 0);
            check(controller.streamSourceFor("subsonic", "b").isLocalFile() && controller.downloadedCount() == 2 &&
                      controller.downloadsWaiting() == 0,
                  "downloads-set-aside-used-again");
        }
    }
    QSettings(dir.filePath("settings.ini"), QSettings::IniFormat)
        .setValue("stream/staleDownloads", QStringList{downloadStem("subsonic:a") + ".mp3"});
    check(!StreamingController(dir.filePath("settings.ini")).streamSourceFor("subsonic", "a").isLocalFile(),
          "downloads-skip-undeleted-after-restart");
    controller.removeDownloads();
    check(controller.downloadedCount() == 0 && !QDir(dir.filePath("downloads")).exists(), "downloads-removed");
    return passed;
}

} // namespace streaming
