#pragma once

#include <QByteArray>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>

QString saveCachedImage(const QByteArray &image, const QString &key, bool png, const QString &category);
/// Keeps file names so saved references still work.
void shrinkOversizedCachedImages();
/// Held while a cover read out of a song file is found and marked used, and while the cleanup removes one.
QMutex &coverCacheMutex();

/// image://cover/<radius>/<source>; source is a file URL or track:<base64 path>; radius is a share of the shorter side.
class CoverImageProvider final : public QQuickImageProvider {
  public:
    CoverImageProvider();
    static QString urlFor(const QString &filePath);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
