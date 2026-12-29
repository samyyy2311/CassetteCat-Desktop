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

struct Listen;

class LibraryController final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QStringList folders READ folders NOTIFY changed)
    Q_PROPERTY(bool autoScan READ autoScan WRITE setAutoScan NOTIFY autoScanChanged)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY tracksChanged)
    Q_PROPERTY(int visibleTrackCount READ visibleTrackCount NOTIFY visibleTracksChanged)
    Q_PROPERTY(QStringList missingFolders READ missingFolders NOTIFY missingFoldersChanged)
    Q_PROPERTY(int lyricsRevision READ lyricsRevision NOTIFY lyricsChanged)
    // Held here, as the page can close and reopen during an import.
    Q_PROPERTY(bool importingHistory READ importingHistory NOTIFY importingHistoryChanged)

  public:
    explicit LibraryController(QObject *parent = nullptr);
    static bool selfCheck();

    enum Role { TrackRole = Qt::UserRole + 1 };

    QStringList folders() const;
    /// Folders that can't be reached, such as on an unplugged drive. Their songs stay in the library.
    QStringList missingFolders() const {
        return m_missingFolders;
    }
    Q_INVOKABLE bool isOnMissingFolder(const QString &filePath) const;
    Q_INVOKABLE void checkMissingFolders();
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
    /// Title and artist, ignoring case, here and on the phone.
    Q_INVOKABLE static QString matchKey(const QVariantMap &track);
    /// Untagged files get "Unknown Artist" (the phone writes "Unknown artist"), so namesakes in different folders
    /// share a match key. Likes leave such songs out.
    static bool noRealArtist(const QString &artist) {
        const QString name = artist.trimmed();
        return name.isEmpty() || name.compare(u"Unknown Artist", Qt::CaseInsensitive) == 0;
    }
    Q_INVOKABLE void removeFolder(const QString &path);
    Q_INVOKABLE void scanNow();
    bool autoScan() const;
    void setAutoScan(bool on);
    Q_INVOKABLE QString localPath(const QUrl &url) const;
    Q_INVOKABLE QString artworkFor(const QString &filePath);
    Q_INVOKABLE void setCustomArtwork(const QString &filePath, const QString &artworkPath);
    Q_INVOKABLE void setAlbumArtwork(const QString &album, const QString &artist, const QString &artworkPath);
    Q_INVOKABLE QVariantList tracksForPaths(const QVariantList &paths) const;
    /// Folders join the library; returns tracks to play, preferring the library's copy.
    Q_INVOKABLE QVariantList openPaths(const QStringList &paths);
    Q_INVOKABLE QStringList availablePaths() const;
    /// Symbols and numbers first, then any script, ignoring leading articles.
    Q_INVOKABLE int compareNames(const QString &left, const QString &right) const;
    Q_INVOKABLE static QString indexLetter(const QString &name);
    Q_INVOKABLE QVariantMap letterRows() const;
    Q_INVOKABLE static QStringList artistNames(const QString &artist);
    QStringList songTitlesBy(const QString &artist) const;
    Q_INVOKABLE void recordListen(const QVariantMap &track, qint64 listenedMs, bool counted = true);
    bool appendPhoneListens(const QList<QJsonObject> &listens);
    /// {listens, imports}: listens after \p since (all imports too when 0), and a counter that changes on each import.
    QJsonObject listensForPhone(qint64 since) const;
    /// Off the main thread; only the latest request counts. With \p to after \p from (ms), the recap covers that range.
    Q_INVOKABLE void loadListeningRecord(int year, int month, qint64 from = 0, qint64 to = 0);
    Q_INVOKABLE void loadRewindOffer(int year, int month);
    Q_INVOKABLE QVariantList recentListens(int count) const;
    Q_INVOKABLE QStringList recentServerPaths(int count) const;
    Q_INVOKABLE QVariantList onThisDay(qint64 now) const;
    /// Off the main thread; added is -1 when saving failed. Playlists are {name, trackPaths} of library songs.
    Q_INVOKABLE void importListeningHistory(const QStringList &paths);
    /// CSV, or ListenBrainz's one-per-line format.
    Q_INVOKABLE bool exportListeningRecord(const QUrl &file, bool listenBrainz) const;
    Q_INVOKABLE bool clearListeningLog();
    Q_INVOKABLE QVariantMap homeRecommendations(const QVariantMap &playCounts, const QVariantMap &seenAt,
                                                const QVariantMap &favorites, const QVariantList &history) const;
    /// Off the main thread; \p done gets the failures and the others' new details.
    Q_INVOKABLE void updateTracksMetadata(const QStringList &filePaths, const QVariantMap &changes,
                                          const QJSValue &done);
    Q_INVOKABLE void updateEachTrackMetadata(const QVariantList &tracks, const QJSValue &done);
    Q_INVOKABLE QStringList moveToTrash(const QStringList &filePaths);
    Q_INVOKABLE bool hasEmbeddedArtwork(const QString &filePath) const;
    Q_INVOKABLE void countMissingArtwork(const QStringList &filePaths);
    Q_INVOKABLE void embedArtwork(const QStringList &filePaths, const QString &artworkUrl);
    Q_INVOKABLE QVariantMap firstPlayableTrack() const;
    Q_INVOKABLE QVariantList playbackTracks() const;
    /// The first seed counts most, and picks come from its source unless everySource is set. Songs in heardPaths come
    /// only when nothing else is left.
    Q_INVOKABLE QVariantList similarTracks(const QVariantList &seeds, const QStringList &excludePaths,
                                           const QStringList &heardPaths, int limit, const QVariantMap &favorites,
                                           const QVariantMap &previous, const QVariantList &serverTracks = {},
                                           const QVariantMap &soundsAlike = {}, bool everySource = false) const;
    /// similarTracks without holding up the interface; similarTracksFound brings the songs.
    Q_INVOKABLE void findSimilarTracks(const QVariantList &seeds, const QStringList &excludePaths,
                                       const QStringList &heardPaths, int limit, const QVariantMap &favorites,
                                       const QVariantMap &previous, const QVariantList &serverTracks,
                                       const QVariantMap &soundsAlike, bool everySource);
    Q_INVOKABLE QVariantMap catalogGroups() const;
    Q_INVOKABLE QString albumKey(const QVariantMap &track) const;
    Q_INVOKABLE QVariantList albumTracks(const QString &key) const;
    /// Copies likes, plays and playlists aside the first time moved songs are followed; false if that failed.
    Q_INVOKABLE bool keepDataBeforeMoves() const;
    /// Sends songsMoved again, for moves noted before anyone listened.
    Q_INVOKABLE void announceMoves();
    Q_INVOKABLE QVariantList visibleTracks() const;
    Q_INVOKABLE void setLibraryFilter(const QString &query, const QString &filter, const QVariantMap &favorites,
                                      const QString &sortMetric, bool ascending, const QVariantList &excludedFolders,
                                      int shortClipSeconds);
    /// When each path was first seen, for the "newest" sort and each album's "added".
    Q_INVOKABLE void setAddedDates(const QVariantMap &seenAt);
    /// {track, line}, best first; empty until indexed.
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
                                     int shortClipSeconds);
    QVariantList parseM3u(const QString &filePath, int *entryCount = nullptr) const;
    // Counts songs that aren't in the library too.
    Q_INVOKABLE QVariantMap readPlaylist(const QString &filePath) const;

  signals:
    void changed();
    void missingFoldersChanged();
    void autoScanChanged();
    void missingArtworkCounted(int count);
    void similarTracksFound(const QVariantList &tracks);
    void tracksChanged();
    /// {old path: new path} for songs that left the library and turned up elsewhere.
    void songsMoved(const QVariantMap &moved);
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
    static bool checkAlbumsAndMoves();
    void noteDepartedSongs(const QVariantList &before);
    void loadDeparted();
    // Plays within half an hour of \p seed, by matchKey, and songs played in the last day.
    struct ListeningHints {
        /// How often each song played within half an hour of a seed, per seed.
        QList<QHash<QString, int>> playedTogether;
        QSet<QString> playedRecently;
        QHash<QString, double> skipRates;
    };
    static ListeningHints playedAround(const QList<Listen> &entries, const QStringList &seedKeys, qint64 now);
    static ListeningHints listeningAround(const QVariantList &seeds);
    // The library and the server, without songs on a drive that isn't connected.
    QVariantList pickableTracks(const QVariantList &serverTracks) const;
    static QVariantList similarAmong(const QVariantList &tracks, const QVariantList &seeds,
                                     const QStringList &excludePaths, const QStringList &heardPaths, int limit,
                                     const QVariantMap &favorites, const QVariantMap &previous,
                                     const QVariantMap &soundsAlike, bool everySource);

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
    void setMissingFolders(const QStringList &missing);
    void setFilter(const QString &query, const QString &format, bool strictFormat, bool favoritesOnly,
                   const QVariantMap &favorites, const QString &sortMetric, bool ascending,
                   const QVariantList &excludedFolders, int shortClipSeconds);
    void rebuildVisibleRows();
    void filterVisibleRows();
    void loadLibraryCache();
    void saveLibraryCache();
    double addedDate(const QVariantMap &track) const;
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
    QStringList m_missingFolders;
    bool m_checkingFolders = false;
    bool m_checkFoldersAgain = false;
    QVariantList m_tracks;
    QVariantList m_departed;
    bool m_departedLoaded = false;
    QList<TrackLyrics> m_lyrics;
    bool m_lyricsRead = false;
    bool m_lyricsLoading = false;
    bool m_lyricsWanted = false;
    mutable QVariantMap m_catalogGroups;
    mutable QHash<QString, QString> m_albumKeys;
    mutable QHash<QString, QStringList> m_songTitlesByArtist;
    int m_lyricsRevision = 0;
    QVector<int> m_sortedRows;
    QVector<int> m_visibleRows;
    QString m_query;
    // Folding every song per keystroke is slow.
    QHash<QString, QString> m_foldedTexts;
    QString m_format;
    QString m_sortMetric;
    QStringList m_excludedFolders;
    QSet<QString> m_favorites;
    QVariantMap m_addedDates;
    bool m_strictFormat = false;
    bool m_favoritesOnly = false;
    bool m_sortAscending = true;
    int m_shortClipSeconds = 0;
    // Off, the library changes only when asked to scan or when folders are added.
    bool m_autoScan = true;
    int m_trackCount = 0;
    QHash<QString, QString> m_artworkUrls;
    QFileSystemWatcher m_folderWatcher;
    QTimer m_watchDebounce;
    QTimer m_cacheSave;
    QProcess m_scanProcess;
    QStringList m_pendingScanPaths;
    QHash<QString, QVariantList> m_scannedTracks;
    QHash<QString, QVariant> m_changedDuringScan;
    int m_folderWatchRequest = 0;
    QString m_activeScanPath;
    QSet<QString> m_changedFolders;
    // Stops a scan that stalled, as on a vanished network drive.
    QTimer m_scanStalled;
    QThreadPool m_fileChanges;
    QString m_fileBeingScanned;
    QStringList m_crashingFiles;
    quint64 m_scanGeneration = 0;
    quint64 m_activeScanGeneration = 0;
    bool m_loadingRecord = false;
    std::optional<std::tuple<int, int, qint64, qint64>> m_queuedRecord;
    int m_rewindOfferRequest = 0;
    int m_missingArtworkCount = 0;
    int m_similarRequest = 0;
    bool m_importingHistory = false;
};
