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

// Ids can hold characters file names can't, so a hash is used.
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

// Listed once for callers that look up many songs.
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
    // Skipped songs may fit once space, quality or wants change.
    if (limitBytes != m_downloadLimit || kbps != m_downloadKbps || m_downloadWanted != wanted)
        m_downloadSkipped.clear();
    m_downloadFailed.clear();
    m_downloadWanted = wanted;
    m_downloadLimit = limitBytes;
    m_downloadKbps = kbps;
    planDownloads();
    downloadNext();
}

// Keeps what fits from the most wanted down; the rest is deleted.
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
            // Skipped for the session rather than fetched and deleted each plan.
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
            // Still on disk, like the playing song; removed later unless wanted.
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
    // Going metered stops the current download too.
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
    // Only idle time counts, so large songs on slow links finish.
    request.setTransferTimeout(streaming::detail::requestTimeoutMs);
    QNetworkReply *reply = trackReply(m_net->get(request), false, false);
    m_download = reply;
    m_downloadPath = path;
    // A short write would leave a truncated song that looks whole.
    const auto write = [part](const QByteArray &data) { return part->write(data) == data.size(); };
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, part, path, write] {
        // Not retried until something changes; measured against all space, as lower songs are only let go once this is
        // whole.
        if (!write(reply->readAll()) || part->size() > m_downloadLimit) {
            m_downloadSkipped.insert(path);
            reply->abort();
        }
    });
    // Queued, as abort() can finish a reply mid-plan.
    connect(
        reply, &QNetworkReply::finished, this,
        [this, reply, part, dir, stem, path, write] {
            const bool written = write(reply->readAll()) && part->flush();
            part->close();
            const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
            // A sign-in or error page instead of the song.
            const bool document = type.startsWith(u"text/") || type.contains(u"json") || type.contains(u"xml");
            const bool ok = written && reply->error() == QNetworkReply::NoError &&
                            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
                            part->size() > 0 && !document;
            const QString name = stem + '.' + extensionFor(type);
            // An old file under this name goes first.
            if (ok && m_staleDownloads.contains(name) && QFile::remove(dir.filePath(name)) &&
                m_staleDownloads.remove(name))
                saveStaleDownloads();
            const bool installed = ok && part->rename(dir.filePath(name));
            if (!installed)
                part->remove();
            // The old file is finally gone.
            else if (m_staleDownloads.remove(name))
                saveStaleDownloads();
            m_setAsideDownloads.remove(name);
            // Failures wait for the next sync; planned or metered stops just requeue.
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
    // No transfer timeout: a paused speaker stops reading as long as it likes.
    QNetworkRequest request(url);
    // Ranges count original bytes, which don't match a transcode.
    if (!range.isEmpty() && !transcode)
        request.setRawHeader("Range", range);
    return trackReply(m_net->get(request), false, false);
}

// Kept across restarts, or an old file could pass for the new server's song.
void StreamingController::saveStaleDownloads() {
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    if (m_staleDownloads.isEmpty())
        settings.remove("stream/staleDownloads");
    else
        settings.setValue("stream/staleDownloads", QStringList(m_staleDownloads.cbegin(), m_staleDownloads.cend()));
}

// Blackout keeps only server songs that can still play.
QVariantList StreamingController::downloadedTracks() const {
    QVariantList kept;
    const QHash<QString, QString> files = downloadedFiles();
    for (const QVariant &track : m_remoteTracks) {
        if (files.contains(downloadStem(track.toMap().value("filePath").toString())))
            kept.append(track);
    }
    return kept;
}

// Another server can reuse song ids.
void StreamingController::removeProviderDownloads(const QString &prefix) {
    const auto fromProvider = [&prefix](const QString &path) { return path.startsWith(prefix); };
    m_downloadWanted.removeIf(fromProvider);
    m_downloadQueue.removeIf(fromProvider);
    if (m_download && fromProvider(m_downloadPath))
        stopDownload();
    // A file in use is never reused and retried next plan.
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
        // Left by a file in use; removed next plan.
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
        // Only Windows refuses to delete an open file.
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
