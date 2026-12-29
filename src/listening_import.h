#pragma once

#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <utility>

/// One line of the listening log. As JSON objects, a long log took six times the memory.
struct Listen {
    Listen() = default;
    Listen(const QJsonObject &entry);
    QJsonObject toJson() const;

    qint64 at = 0;
    qint64 ms = 0;
    QString path;
    QString title;
    QString artist;
    QString album;
    QString genre;
    /// Above 1 only for a month's total.
    int plays = 1;
    bool monthTotal = false;
    bool counted = true;
    bool imported = false;
    bool fromPhone = false;
};

/// Files are recognised by content. In zips, nested too, only history files are read.
namespace listening_import {

/// Empty map when none.
using SongFinder = std::function<QVariantMap(const QString &title, const QString &artist)>;

/// \c listed counts songs that couldn't be read.
struct ImportedPlaylist {
    QString name;
    QList<std::pair<QString, QString>> songs;
    qsizetype listed = 0;
};

/// One import, as their plays may overlap.
QList<QJsonObject> readFiles(const QStringList &paths, const SongFinder &findSong,
                             QList<ImportedPlaylist> *playlists = nullptr);

/// Same song within 75 seconds, or inside a logged listen.
QList<QJsonObject> withoutRepeats(QList<QJsonObject> imported, const QList<Listen> &existing);

/// Such as a ListenBrainz scrobble imported here, timed part way through.
QList<QJsonObject> withoutImportedCopies(const QList<QJsonObject> &live, const QList<Listen> &existing);

bool selfCheck();

} // namespace listening_import
