import QtQuick
import "LibraryTidy.js" as LibraryTidy

// Checks songs against MusicBrainz one at a time, a second apart as MusicBrainz asks, and collects what would change.
// It lives with the window, so a long check keeps going while Settings is closed, and it is saved, so its progress
// and results survive closing the app.
QtObject {
    id: root

    property var songPaths: []
    property int checkedCount: 0
    property bool running: false
    property string problem: ""
    // What the last Apply couldn't change.
    property string applyProblem: ""
    property bool applying: false
    signal applied()
    // Lookups in a row that MusicBrainz refused; a few in a row pause the check instead of skipping on.
    property int failuresInARow: 0
    readonly property bool paused: !running && checkedCount > 0 && checkedCount < songPaths.length
    // Songs whose details would change: { song, changes }
    property var details: []
    // Albums missing a cover, one per MusicBrainz release: { releaseId, album, artist, songs }
    property var covers: []
    property var skippedDetails: ({})
    property var skippedCovers: ({})
    property var checkedBefore: ({})
    property var pendingCovers: ({})
    property var currentSong: null

    readonly property int acceptedDetails: details.filter(item => !skippedDetails[item.song.filePath]).length
    readonly property int acceptedCovers: covers.filter(item => !skippedCovers[item.releaseId]).length
    readonly property bool hasResults: details.length > 0 || covers.length > 0

    Component.onCompleted: {
        let saved = {}
        try {
            saved = JSON.parse(appSettings.loadData("tag-scan", "libraryHealth/tagScan") || "{}") || {}
        } catch (e) {
            console.warn("The saved library check couldn't be read")
        }
        songPaths = saved.songPaths || []
        checkedCount = saved.checkedCount || 0
        details = saved.details || []
        covers = saved.covers || []
        skippedDetails = saved.skippedDetails || {}
        skippedCovers = saved.skippedCovers || {}
        checkedBefore = saved.checkedBefore || {}
    }

    function save() {
        appSettings.saveData("tag-scan", JSON.stringify({
            songPaths: songPaths, checkedCount: checkedCount, details: details, covers: covers,
            skippedDetails: skippedDetails, skippedCovers: skippedCovers, checkedBefore: checkedBefore
        }), "libraryHealth/tagScan")
    }

    function brief(song) {
        return { filePath: song.filePath, title: song.title || "", artist: song.artist || "", album: song.album || "" }
    }

    function isCheckable(song) {
        return song && song.filePath && !song.remoteId && song.format !== "STREAM" && song.title
    }

    function startLibrary(songs) {
        begin(songs.filter(song => isCheckable(song) && !checkedBefore[song.filePath]))
    }

    function start(songs) {
        const checkable = songs.filter(isCheckable)
        if (!running && !paused && !hasResults) {
            begin(checkable)
            return
        }
        // A check under way, or results still to review, are kept, and these songs join them.
        const listed = new Set(songPaths.slice(checkedCount))
        details.forEach(item => listed.add(item.song.filePath))
        covers.forEach(item => item.songs.forEach(song => listed.add(song.filePath)))
        songPaths = songPaths.concat(checkable.map(song => song.filePath).filter(path => !listed.has(path)))
        if (running) save()
        else resume()
    }

    function checkAllAgain(songs) {
        checkedBefore = ({})
        startLibrary(songs)
    }

    function begin(songs) {
        songPaths = songs.map(song => song.filePath)
        checkedCount = 0
        details = []
        covers = []
        skippedDetails = ({})
        skippedCovers = ({})
        problem = ""
        applyProblem = ""
        failuresInARow = 0
        running = songPaths.length > 0
        save()
        lookUpNext()
    }

    function stop() {
        running = false
        save()
    }

    function resume() {
        problem = ""
        failuresInARow = 0
        running = true
        lookUpNext()
    }

    function setDetailSkipped(filePath, skip) {
        skippedDetails = Object.assign({}, skippedDetails, { [filePath]: skip })
        save()
    }

    function setCoverSkipped(releaseId, skip) {
        skippedCovers = Object.assign({}, skippedCovers, { [releaseId]: skip })
        save()
    }

    function setAllDetailsSkipped(skip) {
        const next = {}
        if (skip) details.forEach(item => next[item.song.filePath] = true)
        skippedDetails = next
        save()
    }

    function setAllCoversSkipped(skip) {
        const next = {}
        if (skip) covers.forEach(item => next[item.releaseId] = true)
        skippedCovers = next
        save()
    }

    function lookUpNext() {
        while (running && checkedCount < songPaths.length) {
            const song = library.tracksForPaths([songPaths[checkedCount]])[0]
            if (song) {
                currentSong = song
                services.findMusicBrainzTags(song)
                return
            }
            checkedCount += 1
        }
        running = false
        currentSong = null
        save()
    }

    function apply() {
        const updates = details.filter(item => !skippedDetails[item.song.filePath]).map(item => {
            const update = { filePath: item.song.filePath }
            item.changes.forEach(change => update[change.field] = change.to)
            return update
        })
        // A check can still be running, so only what was reviewed here leaves the lists; new finds stay.
        const reviewedSongs = details.map(item => item.song.filePath)
        const pending = {}
        covers.filter(item => !skippedCovers[item.releaseId]).forEach(item => {
            pending[item.songs[0].filePath] = item.songs.map(song => song.filePath)
            services.applyAlbumCover(item.album, item.artist, "https://coverartarchive.org/release/" + item.releaseId + "/front-1200",
                                     item.songs[0].filePath)
        })
        pendingCovers = Object.assign({}, pendingCovers, pending)
        // The others leave the list once their cover is saved, so one that can't be downloaded stays.
        covers = covers.filter(item => !skippedCovers[item.releaseId])
        skippedCovers = ({})
        applying = true
        library.updateEachTrackMetadata(updates, (failed, changed) => {
            applying = false
            changed.forEach(track => player.updateCurrentTrackMetadata(track))
            details = details.filter(item => !reviewedSongs.includes(item.song.filePath) || failed.includes(item.song.filePath))
            applyProblem = failed.length > 0 ? qsTr("%n song(s) couldn't be changed. They are still listed here.", "", failed.length) : ""
            const stillSkipped = {}
            details.filter(item => skippedDetails[item.song.filePath]).forEach(item => stillSkipped[item.song.filePath] = true)
            skippedDetails = stillSkipped
            save()
            applied()
        })
    }

    function addCover(song, tags) {
        const index = covers.findIndex(item => item.releaseId === tags.releaseId)
        if (index >= 0) {
            const next = covers.slice()
            next[index] = Object.assign({}, next[index], { songs: next[index].songs.concat([brief(song)]) })
            covers = next
        } else {
            covers = covers.concat([{ releaseId: tags.releaseId, album: tags.album || song.album,
                                      artist: tags.artist || song.artist, songs: [brief(song)] }])
        }
    }

    function markChecked(song) {
        checkedBefore[song.filePath] = true
        checkedCount += 1
        // Saving every few songs keeps a closed app from losing more than a few seconds of the check.
        if (checkedCount % 10 === 0) save()
    }

    property Connections lookups: Connections {
        target: services
        // Only the songs that were missing a cover get it in their files; the album's others keep their own.
        function onCoverApplied(album, artist, artworkPath, filePath) {
            const paths = root.pendingCovers[filePath]
            if (!paths) return
            library.embedArtwork(paths, artworkPath)
            const next = Object.assign({}, root.pendingCovers)
            delete next[filePath]
            root.pendingCovers = next
            root.covers = root.covers
                .map(item => Object.assign({}, item, { songs: item.songs.filter(song => !paths.includes(song.filePath)) }))
                .filter(item => item.songs.length > 0)
            root.save()
        }
        function onMusicBrainzTagsReady(filePath, tags, problem) {
            const song = root.currentSong
            if (!root.running || !song || filePath !== song.filePath)
                return
            if (problem === "off") {
                root.running = false
                root.problem = qsTr("MusicBrainz is turned off. Turn it on in Network & Services, then continue.")
                root.save()
                return
            }
            if (problem === "busy") {
                root.failuresInARow += 1
                if (root.failuresInARow >= 3) {
                    // Continue starts again from the first song refused in this run, so none of them is missed.
                    root.checkedCount -= root.failuresInARow - 1
                    root.running = false
                    root.problem = qsTr("MusicBrainz is busy right now. Continue in a few minutes, from where it stopped.")
                    root.save()
                    return
                }
                root.checkedCount += 1
                root.lookUpNext()
                return
            }
            root.failuresInARow = 0
            const changes = LibraryTidy.tagChanges(song, tags, { missingNumbersOnly: true })
            if (changes.length > 0)
                root.details = root.details.concat([{ song: root.brief(song), changes: changes }])
            if (tags.releaseId && !song.artworkUrl && !library.hasEmbeddedArtwork(song.filePath))
                root.addCover(song, tags)
            root.markChecked(song)
            root.lookUpNext()
        }
    }
}
