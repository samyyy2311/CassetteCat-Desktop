import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    readonly property string countText: {
        if (root.activeTab === "songs") {
            const n = (root.viewMode === "list" ? trackList.count : trackGrid.count)
            return qsTr("%n song(s)", "", n)
        }
        const count = root.displayItems.length
        if (root.activeTab === "artists") return qsTr("%n artist(s)", "", count)
        if (root.activeTab === "albums") return qsTr("%n album(s)", "", count)
        if (root.activeTab === "genres") return qsTr("%n genre(s)", "", count)
        return qsTr("%n playlist(s)", "", count)
    }
    required property var appWindow
    required property var streamingController
    required property string protocol
    required property string serviceName
    required property string serviceLabel
    required property string serviceColor
    required property string description
    required property string urlPlaceholder

    readonly property bool connected: protocol === "jellyfin" ? streamingController.jellyfinConnected : streamingController.subsonicConnected
    readonly property string status: protocol === "jellyfin" ? streamingController.jellyfinStatus : streamingController.subsonicStatus
    readonly property var trackModel: protocol === "jellyfin" ? streamingController.jellyfinModel : streamingController.subsonicModel

    // Kept in Main.qml, as the page is rebuilt each visit.
    readonly property string searchQuery: appWindow.serverSearchQueries[protocol] || ""

    function setSearchQuery(text) {
        appWindow.serverSearchQueries = Object.assign({}, appWindow.serverSearchQueries, { [protocol]: text })
    }
    property alias searchVisible: searchBar.expanded
    property alias searchBox: searchBar
    property alias searchInput: searchBar.searchInput
    property string songSortMetric: "title"
    property bool songSortAscending: true
    property string artistSortMetric: "name"
    property bool artistSortAscending: true
    property string albumSortMetric: "album"
    property bool albumSortAscending: true
    property string genreSortMetric: "count"
    property bool genreSortAscending: false

    readonly property string currentSortMetric: {
        if (activeTab === "artists") return artistSortMetric
        if (activeTab === "albums") return albumSortMetric
        if (activeTab === "genres") return genreSortMetric
        return songSortMetric
    }
    readonly property bool currentSortAscending: {
        if (activeTab === "artists") return artistSortAscending
        if (activeTab === "albums") return albumSortAscending
        if (activeTab === "genres") return genreSortAscending
        return songSortAscending
    }

    function setSortMetricForActiveTab(metric) {
        if (activeTab === "artists") {
            artistSortMetric = metric
            artistSortAscending = (metric === "count") ? false : true
        } else if (activeTab === "albums") {
            albumSortMetric = metric
            albumSortAscending = metric === "album" || metric === "artist"
        } else if (activeTab === "genres") {
            genreSortMetric = metric
            genreSortAscending = (metric === "count") ? false : true
        } else {
            songSortMetric = metric
            songSortAscending = (metric === "duration") ? false : true
        }
    }

    function toggleSortDirectionForActiveTab() {
        if (activeTab === "artists") artistSortAscending = !artistSortAscending
        else if (activeTab === "albums") albumSortAscending = !albumSortAscending
        else if (activeTab === "genres") genreSortAscending = !genreSortAscending
        else songSortAscending = !songSortAscending
    }

    property string viewMode: "list"
    property string activeTab: "songs"
    property int modelRevision: 0
    property bool filterOpen: false
    property string formatFilter: "ALL"
    property bool stateLoaded: false

    function stateKey(name) {
        return "remote/" + root.protocol + "/" + name
    }

    function loadState() {
        const tab = appSettings.value(stateKey("tab"), "songs")
        root.activeTab = tab === "playlists" ? "songs" : tab
        root.songSortMetric = appSettings.value(stateKey("songSortMetric"), appSettings.value(stateKey("sortMetric"), "title"))
        root.songSortAscending = Boolean(appSettings.value(stateKey("songSortAscending"), appSettings.value(stateKey("sortAscending"), true)))
        root.artistSortMetric = appSettings.value(stateKey("artistSortMetric"), "name")
        root.artistSortAscending = Boolean(appSettings.value(stateKey("artistSortAscending"), true))
        root.albumSortMetric = appSettings.value(stateKey("albumSortMetric"), "album")
        root.albumSortAscending = Boolean(appSettings.value(stateKey("albumSortAscending"), true))
        root.genreSortMetric = appSettings.value(stateKey("genreSortMetric"), "count")
        root.genreSortAscending = Boolean(appSettings.value(stateKey("genreSortAscending"), false))
        root.viewMode = appSettings.value(stateKey("viewMode"), "list")
        root.formatFilter = appSettings.value(stateKey("formatFilter"), "ALL")
        root.stateLoaded = true
    }

    function saveState(name, value) {
        if (root.stateLoaded) appSettings.setValue(stateKey(name), value)
    }

    anchors.fill: parent

    // Re-sorting a large library per page held up the window.
    Timer {
        id: rowsAdded
        interval: 300
        onTriggered: root.modelRevision++
    }

    Connections {
        target: root.trackModel
        function onRowsInserted() { rowsAdded.start() }
        function onRowsRemoved() { root.modelRevision++ }
        function onModelReset() { root.modelRevision++ }
        function onLayoutChanged() { root.modelRevision++ }
    }


    onActiveTabChanged: saveState("tab", activeTab)
    onSongSortMetricChanged: saveState("songSortMetric", songSortMetric)
    onSongSortAscendingChanged: saveState("songSortAscending", songSortAscending)
    onArtistSortMetricChanged: saveState("artistSortMetric", artistSortMetric)
    onArtistSortAscendingChanged: saveState("artistSortAscending", artistSortAscending)
    onAlbumSortMetricChanged: saveState("albumSortMetric", albumSortMetric)
    onAlbumSortAscendingChanged: saveState("albumSortAscending", albumSortAscending)
    onGenreSortMetricChanged: saveState("genreSortMetric", genreSortMetric)
    onGenreSortAscendingChanged: saveState("genreSortAscending", genreSortAscending)
    onViewModeChanged: saveState("viewMode", viewMode)
    onFormatFilterChanged: saveState("formatFilter", formatFilter)

    readonly property var downloadedPaths: {
        const paths = {}
        if (formatFilter === "DOWNLOADED" && streamingController.downloadedCount > 0)
            streamingController.downloadedTracks().forEach(track => paths[track.filePath] = true)
        return paths
    }

    function matchesFormatFilter(track) {
        if (!track) return false
        if (formatFilter === "ALL" || formatFilter === "RECENTLY_ADDED" || !formatFilter) return true
        if (formatFilter === "DOWNLOADED") return downloadedPaths[track.filePath] === true
        if (formatFilter === "FAVORITES") return appWindow.isFavorite(track.filePath)
        const fmt = String(track.format || "").toUpperCase()
        if (formatFilter === "FLAC") return fmt === "FLAC" || fmt === "WAV" || fmt === "ALAC" || fmt === "LOSSLESS"
        if (formatFilter === "MP3") return fmt === "MP3"
        if (formatFilter === "AAC") return fmt === "AAC" || fmt === "M4A"
        return fmt === formatFilter
    }

    function collectTracks() {
        const tracks = []
        for (let i = 0; i < trackModel.rowCount(); i++) {
            const t = trackModel.data(trackModel.index(i, 0), 0x0101)
            if (t) tracks.push(t)
        }
        return tracks
    }

    function playbackSelection() {
        if (root.activeTab === "songs") return trackContent.sortedTracks
        return root.displayItems.map(item => item.track).filter(track => !!track)
    }

    function addToGroup(result, name, track, query) {
        if (!result[name]) result[name] = { name: name, count: 0, track: track, artist: track.artist || "", year: 0, duration: 0, added: 0, matches: query.length === 0 }
        const group = result[name]
        group.count++
        group.year = Math.max(group.year, track.year || 0)
        group.duration += track.durationSeconds || 0
        group.added = Math.max(group.added, track.dateAdded || 0)
        if (!group.matches && (name.toLowerCase().includes(query) || (track.artist || "").toLowerCase().includes(query)
                || (track.title || "").toLowerCase().includes(query)))
            group.matches = true
    }

    function groups(field) {
        const result = Object.create(null)
        const q = searchQuery.toLowerCase()
        collectTracks().forEach(track => {
            if (!matchesFormatFilter(track)) return
            if (field === "artist") {
                const names = library.artistNames(track.artist || "")
                const credited = names.length > 0 ? names : ["Unknown Artist"]
                credited.forEach(artist => addToGroup(result, artist, track, q))
                return
            }
            let name = ""
            if (field === "album") {
                name = (track.album || "Unknown Album").trim()
            } else if (field === "genre") {
                name = (track.genre || "Soundtrack").trim()
            } else {
                name = (track[field] || "Unknown").trim()
            }
            if (!name) name = (field === "album" ? "Unknown Album" : "Soundtrack")
            addToGroup(result, name, track, q)
        })

        const metric = currentSortMetric
        const asc = currentSortAscending
        const list = Object.values(result).filter(group => group.matches)

        list.sort((a, b) => {
            if (metric === "count") {
                const diff = a.count - b.count
                return asc ? diff : -diff
            }
            if (metric === "artist" && field === "album") {
                const va = (a.artist || "").toLowerCase()
                const vb = (b.artist || "").toLowerCase()
                const cmp = va.localeCompare(vb)
                if (cmp !== 0) return asc ? cmp : -cmp
            }
            const na = (a.name || "").toLowerCase()
            const nb = (b.name || "").toLowerCase()
            const cmp = na.localeCompare(nb)
            if (["year", "duration", "added"].includes(metric)) return appWindow.compareAlbums(a, b, metric, asc) || cmp
            return asc ? cmp : -cmp
        })
        return list
    }

    readonly property var displayItems: {
        const _rev = modelRevision
        const _metric = currentSortMetric
        const _asc = currentSortAscending
        const _q = searchQuery
        const _ff = formatFilter
        if (activeTab === "songs") return trackContent.sortedTracks
        if (activeTab === "artists") return groups("artist")
        if (activeTab === "albums") return groups("album")
        if (activeTab === "genres") return groups("genre")
        return []
    }

    Component {
        id: songCard
        SongCard {
            property var itemData: ({})
            cardWidth: trackGrid.cellWidth - 14
            cardHeight: 220
            track: itemData || ({})
            onClicked: appWindow.playTrack(itemData)
        }
    }

    Component {
        id: artistCard
        ArtistCard {
            property var itemData: ({})
            cardWidth: trackGrid.cellWidth - 16
            cardHeight: 225
            name: itemData && itemData.name ? itemData.name : (itemData && itemData.artist ? itemData.artist : "")
            count: itemData && itemData.count ? itemData.count : 0
            track: itemData && itemData.track ? itemData.track : (itemData && itemData.filePath ? itemData : ({}))
            onClicked: if (name) appWindow.openCatalogDetail("artist", name, track)
        }
    }

    Component {
        id: albumCard
        AlbumCard {
            property var itemData: ({})
            cardWidth: trackGrid.cellWidth - 16
            cardHeight: 235
            name: itemData && itemData.name ? itemData.name : (itemData && itemData.album ? itemData.album : "")
            artist: itemData && itemData.artist ? itemData.artist : ""
            count: itemData && itemData.count ? itemData.count : 0
            track: itemData && itemData.track ? itemData.track : (itemData && itemData.filePath ? itemData : ({}))
            onClicked: if (name) appWindow.openCatalogDetail("album", name, track)
        }
    }

    Component {
        id: genreCard
        CategoryCard {
            property var itemData: ({})
            cardWidth: trackGrid.cellWidth - 16
            cardHeight: 110
            name: itemData && itemData.name ? itemData.name : (itemData && itemData.genre ? itemData.genre : "")
            count: itemData && itemData.count ? itemData.count : 0
            track: itemData && itemData.track ? itemData.track : (itemData && itemData.filePath ? itemData : ({}))
            onClicked: if (name) appWindow.openCatalogDetail("genre", name, track)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: root.connected

        PageToolbar {
            tabs: [
                { id: "songs", label: qsTr("Songs") },
                { id: "artists", label: qsTr("Artists") },
                { id: "albums", label: qsTr("Albums") },
                { id: "genres", label: qsTr("Genres") }
            ]
            current: root.activeTab
            onSelected: id => root.activeTab = id

            Row {
                spacing: 8
                visible: root.activeTab === "songs"

                Repeater {
                    model: [
                        { id: "ALL", label: qsTr("ALL") },
                        { id: "FAVORITES", label: qsTr("♥ FAVORITES") }
                    ]

                    FilterChip {
                        required property var modelData
                        text: modelData.label
                        selected: root.formatFilter === modelData.id
                        onClicked: root.formatFilter = modelData.id
                    }
                }
            }

            PressDepthIconButton {
                visible: root.activeTab === "songs"
                boxSize: 34
                iconSize: 16
                iconName: root.viewMode === "grid" ? "grid-2x2" : "list"
                tint: textPrimary
                tooltipText: root.viewMode === "grid" ? qsTr("Detailed Grid View (Click for List)") : qsTr("List View (Click for Grid)")
                onClicked: root.viewMode = (root.viewMode === "list" ? "grid" : "list")
            }

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "play"
                tint: recordRedHover
                tooltipText: qsTr("Play All")
                onClicked: {
                    const t = root.playbackSelection()
                    if (t.length) appWindow.startPlayback(t, 0, false)
                }
            }

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "shuffle"
                tint: textPrimary
                tooltipText: qsTr("Shuffle")
                onClicked: appWindow.shufflePlayback(root.playbackSelection())
            }

            ExpandableSearchBar {
                id: searchBar
                boxSize: 34
                iconSize: 16
                expandedWidth: 175
                placeholder: qsTr("Search...")
                text: root.searchQuery
                onTextChanged: searchDelay.restart()
                onCleared: root.setSearchQuery("")

                // Each search walks the whole library.
                Timer {
                    id: searchDelay
                    interval: 150
                    onTriggered: root.setSearchQuery(searchBar.text)
                }
            }

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "sliders-horizontal"
                tint: textPrimary
                highlighted: root.filterOpen || root.formatFilter !== "ALL"
                tooltipText: qsTr("Refine & Sort")
                Accessible.name: qsTr("Refine and sort")
                onClicked: root.filterOpen = !root.filterOpen
            }

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "refresh-cw"
                tint: textPrimary
                tooltipText: qsTr("Refresh library")
                onClicked: streamingController.refreshLibrary()
            }

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "log-out"
                tint: textSecondary
                tooltipText: qsTr("Disconnect server")
                onClicked: disconnectPopup.open()
            }
        }

        Label {
            // Only a failed refresh sets this while connected.
            text: root.protocol === "jellyfin" ? root.appWindow.jellyfinError : root.appWindow.subsonicError
            visible: text !== ""
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 8
            color: danger
            font.family: bodyFont
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        Item {
            id: trackContent
            Layout.fillWidth: true
            Layout.fillHeight: true
            transform: Translate { id: tabShift }

            Connections {
                target: root
                function onActiveTabChanged() { tabEnter.restart() }
            }

            EnterAnimation {
                id: tabEnter
                target: trackContent
                shift: tabShift
                distance: 6
                duration: UiConstants.durationFast
            }

            readonly property int visibleCount: trackList.visible ? trackList.count : trackGrid.count

            property var sortedTracks: {
                const revision = root.modelRevision
                const m = root.songSortMetric
                const asc = root.songSortAscending
                const q = root.searchQuery.toLowerCase()
                const rows = root.trackModel.rowCount()
                const list = []
                for (let i = 0; i < rows; i++) {
                    const t = root.trackModel.data(root.trackModel.index(i, 0), 0x0101)
                    if (!t) continue
                    if (!root.matchesFormatFilter(t)) continue
                    if (q.length > 0 && !(
                        (t.title || "").toLowerCase().includes(q) ||
                        (t.artist || "").toLowerCase().includes(q) ||
                        (t.album || "").toLowerCase().includes(q)
                    )) continue
                    list.push(t)
                }
                list.sort((a, b) => {
                    if (root.formatFilter === "RECENTLY_ADDED") return (b.dateAdded || 0) - (a.dateAdded || 0)
                    if (m === "duration") {
                        const da = a.durationSeconds || 0
                        const db = b.durationSeconds || 0
                        return asc ? da - db : db - da
                    }
                    const va = (a[m] || "").toLowerCase()
                    const vb = (b[m] || "").toLowerCase()
                    return asc ? va.localeCompare(vb) : vb.localeCompare(va)
                })
                return list
            }

            AppGridView {
                id: trackGrid
                visible: root.viewMode === "grid" || root.activeTab !== "songs"
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: 8
                bottomMargin: 32 + root.appWindow.pageBottomInset
                clip: true
                model: root.activeTab === "songs" && root.formatFilter === "ALL"
                    && root.searchQuery.length === 0 && root.songSortMetric === "title" && root.songSortAscending
                    ? root.trackModel : root.displayItems
                readonly property int cols: Math.max(2, Math.floor((width - 8) / (root.activeTab === "albums" ? 195 : 180)))
                cellWidth: Math.floor((width - 8) / cols)
                cellHeight: root.activeTab === "albums" ? 255 : (root.activeTab === "genres" ? 120 : 240)
                reuseItems: true
                ScrollBar.vertical: AutoHideScrollBar {}

                delegate: Item {
                    width: trackGrid.cellWidth
                    height: root.activeTab === "albums" ? 245 : (root.activeTab === "genres" ? 115 : 230)

                    Loader {
                        id: cardLoader
                        anchors.centerIn: parent
                        width: parent.width - (root.activeTab === "songs" ? 14 : 16)
                        height: root.activeTab === "genres" ? 110 : root.activeTab === "albums" ? 235 : root.activeTab === "artists" ? 225 : 220
                        property var itemData: root.activeTab === "songs"
                            ? ((typeof model !== "undefined" && typeof model.track !== "undefined" && model.track !== null) ? model.track : (typeof modelData !== "undefined" ? modelData : null))
                            : (typeof modelData !== "undefined" ? modelData : (typeof model !== "undefined" ? model : null))
                        sourceComponent: root.activeTab === "songs" ? songCard : root.activeTab === "artists" ? artistCard : root.activeTab === "albums" ? albumCard : root.activeTab === "genres" ? genreCard : null
                        Binding {
                            target: cardLoader.item
                            property: "itemData"
                            value: cardLoader.itemData
                        }
                    }
                }
            }

            AppListView {
                id: trackList
                bottomMargin: root.appWindow.pageBottomInset
                visible: root.viewMode === "list" && root.activeTab === "songs"
                anchors.fill: parent
                clip: true
                spacing: 2
                reuseItems: true
                ScrollBar.vertical: AutoHideScrollBar {}
                model: trackContent.sortedTracks

                delegate: SongRow {
                    width: trackList.width
                    track: modelData
                    showSourceBadge: false
                    showFormatBadge: false
                    cardBg: "transparent"
                    hoverBg: surfaceElevated
                    activeBg: surfaceCard
                    onClicked: appWindow.playTrack(modelData)
                    onFavoriteClicked: appWindow.toggleFavorite(modelData.filePath)
                }
            }

            LoadingBar {
                anchors.fill: parent
                visible: root.streamingController.remoteLibraryLoading && trackContent.visibleCount === 0
            }

            EmptyState {
                readonly property bool narrowed: root.searchQuery.length > 0 || root.formatFilter !== "ALL"
                anchors.fill: parent
                visible: !streamingController.remoteLibraryLoading && trackContent.visibleCount === 0
                catImage: "qrc:/qt/qml/CassetteCat/assets/01-orange-headphones.png"
                title: narrowed ? qsTr("No Songs Found") : qsTr("No Tracks Yet")
                subtitle: narrowed ? qsTr("Try resetting format filters or changing search keywords") : qsTr("Refresh to pull your %1 library").arg(root.serviceName)
                actionLabel: narrowed ? qsTr("Reset Filters") : qsTr("Refresh Now")
                onActionClicked: {
                    if (!narrowed) {
                        streamingController.refreshLibrary()
                        return
                    }
                    root.formatFilter = "ALL"
                    root.searchInput.text = ""
                }
            }
        }
    }

    // So the form's buttons don't hide behind the player bar.
    Flickable {
        id: connectView
        anchors.fill: parent
        visible: !root.connected
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        bottomMargin: root.appWindow.pageBottomInset
        contentHeight: Math.max(connectForm.implicitHeight + 64, height - bottomMargin)
        ScrollBar.vertical: AutoHideScrollBar {}

        ServerConnectForm {
            id: connectForm
            anchors.centerIn: parent
            width: Math.min(connectView.width - 80, 440)
            appWindow: root.appWindow
            streamingController: root.streamingController
            protocol: root.protocol
            serviceLabel: root.serviceLabel
            serviceColor: root.serviceColor
            description: root.description
            urlPlaceholder: root.urlPlaceholder
            onDisconnectRequested: disconnectPopup.open()
        }
    }

    LibraryRefineSheet {
        // Inside the page, the player bar would cover the last options.
        parent: root.appWindow.contentItem
        isOpen: root.filterOpen
        activeTab: root.activeTab
        currentFilter: root.formatFilter
        serverSongs: true
        currentSongSort: root.songSortMetric
        currentArtistSort: root.artistSortMetric
        currentAlbumSort: root.albumSortMetric
        currentGenreSort: root.genreSortMetric
        currentSortAscending: root.currentSortAscending
        onFilterSelected: filterId => root.formatFilter = filterId
        onSortSelected: sortId => root.setSortMetricForActiveTab(sortId)
        onSortDirectionToggled: root.toggleSortDirectionForActiveTab()
        onResetRequested: {
            root.formatFilter = "ALL"
            root.setSearchQuery("")
            root.searchInput.text = ""
            root.songSortMetric = "title"
            root.songSortAscending = true
            root.artistSortMetric = "name"
            root.artistSortAscending = true
            root.albumSortMetric = "album"
            root.albumSortAscending = true
            root.genreSortMetric = "count"
            root.genreSortAscending = false
        }
        onClosed: root.filterOpen = false
    }

    Component.onCompleted: {
        root.loadState()
    }

    ConfirmPopup {
        id: disconnectPopup
        title: qsTr("Disconnect %1?").arg(root.serviceName)
        subtitle: qsTr("You will need to sign in again")
        message: qsTr("Your saved login is removed and this server's songs leave your library until you connect again. Songs downloaded from it are deleted from this computer, and nothing is deleted from the server.")
        iconName: "log-out"
        confirmText: qsTr("Disconnect")
        destructive: true
        onConfirmed: {
            streamingController.disconnectServer(root.protocol)
            connectForm.setError("")
        }
    }

}
