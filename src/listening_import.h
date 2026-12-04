#pragma once

#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <utility>

/// Listening history downloaded from Spotify, Apple Music, YouTube Music and ListenBrainz, read into listening log
/// entries. A file chosen directly is recognised by what's in it, whatever it's called. In a zip, including zips inside
/// zips, only the history files are read, as the downloads hold much else, some of it hundreds of megabytes.
namespace listening_import {

/// The library track a play from elsewhere was of, or an empty map, so the play counts towards that song.
using SongFinder = std::function<QVariantMap(const QString &title, const QString &artist)>;

/// A playlist in a download, each song as its title and artist.
// A playlist as a service lists it: its songs by title and artist, of \c listed, counting songs that couldn't be read.
struct ImportedPlaylist {
    QString name;
    QList<std::pair<QString, QString>> songs;
    qsizetype listed = 0;
};

/// Reads the chosen files as one import, as their plays may overlap, and the playlists they hold into \p playlists.
QList<QJsonObject> readFiles(const QStringList &paths, const SongFinder &findSong,
                             QList<ImportedPlaylist> *playlists = nullptr);

/// \p imported without the plays already in \p existing or earlier in \p imported: the same song within 75 seconds,
/// as two downloads of the same plays time them differently, or within a listen already logged.
QList<QJsonObject> withoutRepeats(QList<QJsonObject> imported, const QList<QJsonObject> &existing);

/// \p live without the listens already in \p existing as an import, such as a ListenBrainz scrobble of the same play
/// imported on this device, timed part way through it.
QList<QJsonObject> withoutImportedCopies(const QList<QJsonObject> &live, const QList<QJsonObject> &existing);

bool selfCheck();

} // namespace listening_import
