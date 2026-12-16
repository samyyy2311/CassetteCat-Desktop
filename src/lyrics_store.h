#pragma once

#include <QString>
#include <QVariantMap>

/// Per-song lyrics files. Kept out of settings.ini, which QSettings rewrites whole on every change.
namespace lyrics {

struct Stored {
    QString text;
    QString provider;
    qint64 missingAt = 0;
    // Picked or written by hand: shown before the song's own lyrics, and never replaced by a lookup.
    bool chosen = false;
};

QString key(const QString &title, const QString &artist, const QString &album);
QString keyFor(const QVariantMap &track);
Stored load(const QString &key);
/// Returns false if nothing was written: the file couldn't be, or a lookup's lyrics would replace ones picked by hand.
bool save(const QString &key, const QString &text, const QString &provider, bool chosen = false);
// Keeps lyrics the user chose with their song when its title, artist or album changes.
void keepChosen(const QString &oldKey, const QString &newKey);
void markMissing(const QString &key);
bool missingRecently(const Stored &stored);
void moveFromSettings();

} // namespace lyrics
