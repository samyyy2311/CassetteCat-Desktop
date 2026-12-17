#pragma once

#include <QString>
#include <QVariantMap>

/// Kept out of settings.ini, which is rewritten whole on every change.
namespace lyrics {

struct Stored {
    QString text;
    QString provider;
    qint64 missingAt = 0;
    // Shown before the song's own lyrics and never replaced by a lookup.
    bool chosen = false;
};

QString key(const QString &title, const QString &artist, const QString &album);
QString keyFor(const QVariantMap &track);
Stored load(const QString &key);
/// False when nothing was written, including when a lookup would replace hand-picked lyrics.
bool save(const QString &key, const QString &text, const QString &provider, bool chosen = false);
// Follows title, artist or album changes.
void keepChosen(const QString &oldKey, const QString &newKey);
void markMissing(const QString &key);
bool missingRecently(const Stored &stored);
void moveFromSettings();

} // namespace lyrics
