#include "image_cache.h"

#include "audio_metadata.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace {

// Nothing shows larger than kFullArtworkSize; images that fit are kept byte for byte.
QByteArray fitForCache(const QByteArray &image, bool png) {
    QBuffer input;
    input.setData(image);
    QImageReader reader(&input);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (!size.isValid() || (size.width() <= kFullArtworkSize && size.height() <= kFullArtworkSize))
        return image;
    QImage fitted =
        reader.read().scaled(kFullArtworkSize, kFullArtworkSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (fitted.isNull())
        return image;
    // Must match the extension; JPEG has no alpha, so it's flattened on black.
    if (!png && fitted.hasAlphaChannel()) {
        QImage flat(fitted.size(), QImage::Format_RGB32);
        flat.fill(Qt::black);
        QPainter(&flat).drawImage(0, 0, fitted);
        fitted = flat;
    }
    QByteArray output;
    QBuffer buffer(&output);
    buffer.open(QIODevice::WriteOnly);
    return fitted.save(&buffer, png ? "PNG" : "JPEG", png ? -1 : 92) ? output : image;
}

} // namespace

void shrinkOversizedCachedImages() {
    const QString root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    for (const QString &category : {QStringLiteral("covers"), QStringLiteral("artists")}) {
        QDirIterator it(root + "/" + category, QDir::Files);
        while (it.hasNext()) {
            const QString path = it.next();
            const QSize size = QImageReader(path).size();
            if (size.width() <= kFullArtworkSize && size.height() <= kFullArtworkSize)
                continue;
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray original = file.readAll();
            file.close();
            const QByteArray fitted = fitForCache(original, path.endsWith(QStringLiteral(".png")));
            if (fitted.size() >= original.size())
                continue;
            QSaveFile output(path);
            if (output.open(QIODevice::WriteOnly) && output.write(fitted) == fitted.size())
                output.commit();
        }
    }
    // Covers read out of song files are made again when missing, so the least recently used go once they pass a
    // limit. Downloaded and chosen ones can't be, so they stay. Ones used in the last day stay too, as a song showing
    // now may hold its cover's address.
    constexpr qint64 kMaxExtractedCovers = qint64(2) << 30;
    const QDateTime dayAgo = QDateTime::currentDateTime().addDays(-1);
    const QFileInfoList extracted = QDir(root + "/covers_v2").entryInfoList(QDir::Files, QDir::Time | QDir::Reversed);
    qint64 total = 0;
    for (const QFileInfo &file : extracted)
        total += file.size();
    for (const QFileInfo &file : extracted) {
        if (total <= kMaxExtractedCovers)
            break;
        const QMutexLocker lock(&coverCacheMutex());
        // Read again, as the cover may have been used since the list was made.
        if (QFileInfo(file.filePath()).lastModified() > dayAgo)
            continue;
        if (QFile::remove(file.filePath()))
            total -= file.size();
    }
}

QMutex &coverCacheMutex() {
    static QMutex mutex;
    return mutex;
}

QString saveCachedImage(const QByteArray &image, const QString &key, bool png, const QString &category) {
    if (image.isEmpty()) {
        return {};
    }

    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/" + category;
    QDir().mkpath(cacheDir);
    const QString path = cacheDir + "/" +
                         QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) +
                         (png ? ".png" : ".jpg");
    if (!QFileInfo::exists(path)) {
        const QByteArray fitted = fitForCache(image, png);
        QSaveFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(fitted) != fitted.size() || !output.commit()) {
            return {};
        }
    }
    return QUrl::fromLocalFile(path).toString();
}

CoverImageProvider::CoverImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

QString CoverImageProvider::urlFor(const QString &filePath) {
    // Base64 survives QML URL handling. The leading 0 is the corner radius.
    const auto options = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;
    return QStringLiteral("image://cover/0/track:") + QString::fromLatin1(filePath.toUtf8().toBase64(options));
}

QImage CoverImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    const double radiusFraction = id.section('/', 0, 0).toDouble();
    const QString source = id.section('/', 1);
    const auto contents = [](const QString &path) {
        QFile file(path);
        return path.isEmpty() || !file.open(QIODevice::ReadOnly) ? QByteArray() : file.readAll();
    };
    QByteArray bytes;
    if (source.startsWith(QStringLiteral("track:"))) {
        const QString trackPath =
            QString::fromUtf8(QByteArray::fromBase64(source.mid(6).toLatin1(), QByteArray::Base64UrlEncoding));
        const int longEdge = qMax(requestedSize.width(), requestedSize.height());
        const int edge = longEdge > 512 ? kFullArtworkSize : 512;
        // The startup cleanup can remove the file between finding and reading it. Asking again makes it anew, and
        // the cleanup removes each file only once.
        const QString found = QUrl(extractEmbeddedArtwork(trackPath, edge)).toLocalFile();
        bytes = contents(found);
        if (bytes.isEmpty() && !found.isEmpty())
            bytes = contents(QUrl(extractEmbeddedArtwork(trackPath, edge)).toLocalFile());
    } else if (source.startsWith(QStringLiteral("qrc:"))) {
        bytes = contents(':' + QUrl(source).path());
    } else {
        bytes = contents(QUrl(source).toLocalFile());
    }
    // Qt warns on every failed request, so a missing cover is a 1x1 image.
    if (bytes.isEmpty()) {
        *size = QSize(1, 1);
        QImage none(1, 1, QImage::Format_ARGB32_Premultiplied);
        none.fill(Qt::transparent);
        return none;
    }

    QBuffer buffer(&bytes);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    *size = reader.size();
    // Unlaid-out items request 0x0.
    if (requestedSize.isEmpty() || !size->isValid())
        return reader.read();

    // Cropped and rounded here, so QML needs no mask layers.
    reader.setScaledSize(size->scaled(requestedSize, Qt::KeepAspectRatioByExpanding));
    QImage image = reader.read();
    if (image.isNull())
        return {};
    if (image.width() < requestedSize.width() || image.height() < requestedSize.height())
        image = image.scaled(requestedSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    image = image.copy((image.width() - requestedSize.width()) / 2, (image.height() - requestedSize.height()) / 2,
                       requestedSize.width(), requestedSize.height());
    const double radius = radiusFraction * qMin(requestedSize.width(), requestedSize.height());
    if (radius <= 0)
        return image;

    QImage rounded(requestedSize, QImage::Format_ARGB32_Premultiplied);
    rounded.fill(Qt::transparent);
    QPainter painter(&rounded);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(image);
    painter.drawRoundedRect(QRectF(QPointF(0, 0), QSizeF(requestedSize)), radius, radius);
    return rounded;
}
