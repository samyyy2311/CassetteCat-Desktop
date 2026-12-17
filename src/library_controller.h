#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJSValue>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <functional>
#include <optional>
#include <tuple>
#include <utility>

class LibraryController final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QStringList folders READ folders NOTIFY changed)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY tracksChanged)
    Q_PROPERTY(int visibleTrackCount READ visibleTrackCount NOTIFY visibleTracksChanged)
    Q_PROPERTY(int lyricsRevision READ lyricsRevision NOTIFY lyricsChanged)
    // Held here rather than by the page, which may be closed and opened again while an import runs.
    Q_PROPERTY(bool importingHistory READ importingHistory NOTIFY importingHistoryChanged)

  public:
    explicit LibraryController(QObject *parent = nullptr);
    static bool selfCheck();

    enum Role { TrackRole = Qt::UserRole + 1 };

    QStringList folders() const;
    int trackCount() const {
        return m_trackCount;
    }
    int visibleTrackCount() const {
        return m_visibleRows.size();
    }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void loadFolder(const QUrl &url);
    /// The key that makes two tracks the same song, here and on the phone: title and artist, ignoring case.
    Q_INVOKABLE static QString matchKey(const QVariantMap &track);
    Q_INVOKABLE void removeFolder(const QString &path);
    Q_INVOKABLE QString localPath(const QUrl &url) const;
    Q_INVOKABLE QString artworkFor(const QString &filePath);
    Q_INVOKABLE void setCustomArtwork(const QString &filePath, const QString &artworkPath);
    Q_INVOKABLE void setAlbumArtwork(const QString &album, const QString &artist, const QString &artworkPath);
    Q_INVOKABLE QVariantList tracksForPaths(const QVariantList &paths) const;
    /// Takes files and folders opened or dropped from outside the app: folders join the library, and the tracks to
    /// play for the rest are returned, using the library's copy of a song when it has one. Other files are skipped.
    Q_INVOKABLE QVariantList openPaths(const QStringList &paths);
    Q_INVOKABLE QStringList availablePaths() const;
    /// Orders names for display: symbols and numbers first, then letters in any script, ignoring leading articles.
    Q_INVOKABLE int compareNames(const QString &left, const QString &right) const;
    /// The letter, A to Z, a name is filed under in a sorted list, or "#" for numbers, symbols and other scripts.
    Q_INVOKABLE static QString indexLetter(const QString &name);
    Q_INVOKABLE QVariantMap letterRows() const;
    Q_INVOKABLE static QStringList artistNames(const QString &artist);
    /// Up to three titles of the library's songs credited to \p artist.
    QStringList songTitlesBy(const QString &artist) const;
    Q_INVOKABLE void recordListen(const QVariantMap &track, qint64 listenedMs, bool counted = true);
    bool appendPhoneListens(const QList<QJsonObject> &listens);
    /// For the phone: {listens, imports}, the listens made here after \p since, all imported ones too when it's 0, and
    /// a number that changes whenever plays are imported here.
    QJsonObject listensForPhone(qint64 since) const;
    /// Works out, off the main thread, the record of the whole log from both devices and of \p year, or one \p month
    /// (0-11) of it, then emits listeningRecordLoaded with {totals, recap, years}. Only the latest request is answered.
    /// With \p to after \p from, the recap is instead of the single listens from \p from up to \p to (ms).
    Q_INVOKABLE void loadListeningRecord(int year, int month, qint64 from = 0, qint64 to = 0);
    /// Works out, off the main thread, the record of \p year, or one \p month (0-11) of it, alone, then emits
    /// rewindOfferLoaded with it and its year and month.
    Q_INVOKABLE void loadRewindOffer(int year, int month);
    /// The latest \p count single listens, newest first, as {track, at}.
    Q_INVOKABLE QVariantList recentListens(int count) const;
    /// The latest distinct server songs played, newest first, however many local plays came since.
    Q_INVOKABLE QStringList recentServerPaths(int count) const;
    Q_INVOKABLE QVariantList onThisDay(qint64 now) const;
    /// Reads listening history downloaded from other music services, off the main thread, and adds the plays not
    /// already in the log, then emits listeningHistoryImported with how many were added (-1 when saving failed) and
    /// found, and the playlists the files hold, as {name, trackPaths} of the library's songs, of \p playlistSongs
    /// listed.
    Q_INVOKABLE void importListeningHistory(const QStringList &paths);
    /// Writes every listen to \p file as CSV, or in ListenBrainz's listen format, one play a line.
    Q_INVOKABLE bool exportListeningRecord(const QUrl &file, bool listenBrainz) const;
    Q_INVOKABLE bool clearListeningLog();
    Q_INVOKABLE QVariantMap homeRecommendations(const QVariantMap &playCounts, const QVariantMap &seenAt,
                                                const QVariantMap &favorites, const QVariantList &history) const;
    /// These write the files off the main thread, as a long list takes a while, then call \p done with the ones that
    /// couldn't be changed and the new details of the others.
    Q_INVOKABLE void updateTracksMetadata(const QStringList &filePaths, const QVariantMap &changes,
                                          const QJSValue &done);
    Q_INVOKABLE void updateEachTrackMetadata(const QVariantList &tracks, const QJSValue &done);
    /// Returns the files that were moved.
    Q_INVOKABLE QStringList moveToTrash(const QStringList &filePaths);
    Q_INVOKABLE bool hasEmbeddedArtwork(const QString &filePath) const;
    Q_INVOKABLE void countMissingArtwork(const QStringList &filePaths);
    Q_INVOKABLE void embedArtwork(const QStringList &filePaths, const QString &artworkUrl);
    Q_INVOKABLE QVariantMap firstPlayableTrack() const;
    Q_INVOKABLE QVariantList playbackTracks() const;
    Q_INVOKABLE QVariantList similarTracks(const QVariantMap &seed, const QStringList &excludePaths, int limit,
                                           const QVariantMap &favorites, const QVariantMap &playCounts,
                                           const QVariantMap &previous, const QVariantList &serverTracks = {},
                                           const QVariantMap &soundsAlike = {}) const;
    Q_INVOKABLE QVariantMap catalogGroups() const;
    Q_INVOKABLE QVariantList visibleTracks() const;
    Q_INVOKABLE void setLibraryFilter(const QString &query, const QString &filter, const QVariantMap &favorites,
                                      const QString &sortMetric, bool ascending, const QVariantList &excludedFolders,
                                      bool ignoreShortClips);
    /// Lyric lines matching every word of \p query, as {track, line}, best first. Empty until the index is built.
    Q_INVOKABLE QVariantList lyricMatches(const QString &query);
    Q_INVOKABLE void loadLyrics();
    Q_INVOKABLE void releaseLyrics();
    int lyricsRevision() const {
        return m_lyricsRevision;
    }
    bool importingHistory() const {
        return m_importingHistory;
    }
    void addLyrics(const QString &key, const QString &text);
    Q_INVOKABLE void setSearchFilter(const QString &query, const QString &format, const QVariantList &excludedFolders,
                                     bool ignoreShortClips);
    Q_INVOKABLE QVariantList parseM3u(const QString &filePath) const;

  signals:
    void changed();
    void missingArtworkCounted(int count);
    void tracksChanged();
    void visibleTracksChanged();
    void lyricsChanged();
    void listensChanged();
    void listeningRecordLoaded(const QVariantMap &record);
    void rewindOfferLoaded(const QVariantMap &recap);
    void listeningHistoryImported(int added, int found, const QVariantList &playlists, int playlistSongs);
    void importingHistoryChanged();

  private:
    static bool checkSortKeys();
    static bool checkFilters();
    static bool checkLyricSearch();
    static bool checkRecap();
    static bool checkTagEdits();
    static bool checkFolders();
    static bool checkPlaylistMatches();
    static bool checkSimilarTracks();
    // How often each song, by matchKey, was played within half an hour of a play of \p seed, and the songs played in
    // the last day.
    static std::pair<QHash<QString, int>, QSet<QString>> listeningAround(const QVariantMap &seed);

    void finishImport(int added, int found, const QVariantList &playlists, int playlistSongs);
    void setImportingHistory(bool importing);
    static void preloadListeningLog();
    void changeFiles(const std::function<QStringList()> &change, std::function<void(const QStringList &)> finish);
    void applyTracks(QVariantList &tracks);
    void publishTrackChanges();
    void setFolderPaths(QStringList paths);
    void startScan();
    void rescanChangedFolders();
    void finishScan();
    void updateFolderWatch();
    void setFilter(const QString &query, const QString &format, bool strictFormat, bool favoritesOnly,
                   const QVariantMap &favorites, const QString &sortMetric, bool ascending,
                   const QVariantList &excludedFolders, bool ignoreShortClips);
    void rebuildVisibleRows();
    void filterVisibleRows();
    void loadLibraryCache();
    void saveLibraryCache();
    bool isAvailable(const QVariantMap &track) const;
    bool matchesVisibleFilter(const QVariantMap &track) const;
    bool matchesQuery(const QVariantMap &track, const QString &query, const QString &folded);
    void readLyrics();

    struct TrackLyrics {
        int row;
        QStringList lines;
        QStringList folded;
    };
    static TrackLyrics indexedLyrics(int row, const QStringList &lines);
    struct LyricsSource {
        int row;
        QString text;
        QString key;
    };
    QList<LyricsSource> lyricsSources() const;
    static QList<TrackLyrics> indexLyrics(const QList<LyricsSource> &sources);

    QStringList m_folders;
    QVariantList m_tracks;
    QList<TrackLyrics> m_lyrics;
    bool m_lyricsRead = false;
    bool m_lyricsLoading = false;
    bool m_lyricsWanted = false;
    mutable QVariantMap m_catalogGroups;
    mutable QHash<QString, QStringList> m_songTitlesByArtist;
    int m_lyricsRevision = 0;
    // Every song that can play, in the chosen order, so a search only has to filter it.
    QVector<int> m_sortedRows;
    QVector<int> m_visibleRows;
    QString m_query;
    // Song details as foldedForSearch gives them, as folding every one on each key typed is slow.
    QHash<QString, QString> m_foldedTexts;
    QString m_format;
    QString m_sortMetric;
    QStringList m_excludedFolders;
    QSet<QString> m_favorites;
    bool m_strictFormat = false;
    bool m_favoritesOnly = false;
    bool m_sortAscending = true;
    bool m_ignoreShortClips = false;
    int m_trackCount = 0;
    QHash<QString, QString> m_artworkUrls;
    QFileSystemWatcher m_folderWatcher;
    QTimer m_watchDebounce;
    QTimer m_cacheSave;
    QProcess m_scanProcess;
    QStringList m_pendingScanPaths;
    QHash<QString, QVariantList> m_scannedTracks;
    // Songs whose tags were saved since the scan started, by path, as it may have read them before.
    QHash<QString, QVariant> m_changedDuringScan;
    int m_folderWatchRequest = 0;
    QString m_activeScanPath;
    // Folders with changes since they were last scanned.
    QSet<QString> m_changedFolders;
    // Stops a scan that has stopped reading files, as on a network drive that went away.
    QTimer m_scanStalled;
    QThreadPool m_fileChanges;
    // The file a scan is reading, and the ones that crashed one.
    QString m_fileBeingScanned;
    QStringList m_crashingFiles;
    quint64 m_scanGeneration = 0;
    quint64 m_activeScanGeneration = 0;
    bool m_loadingRecord = false;
    std::optional<std::tuple<int, int, qint64, qint64>> m_queuedRecord;
    // Only the latest Rewind offer asked for is answered, so an older one finishing last can't replace it.
    int m_rewindOfferRequest = 0;
    int m_missingArtworkCount = 0;
    bool m_importingHistory = false;
};
