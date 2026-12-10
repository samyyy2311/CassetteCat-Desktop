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
        return count + " " + root.activeTab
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
    readonly property bool connecting: protocol === "jellyfin" ? appWindow.jellyfinConnecting : appWindow.subsonicConnecting
    readonly property string status: protocol === "jellyfin" ? streamingController.jellyfinStatus : streamingController.subsonicStatus
    readonly property string errorText: protocol === "jellyfin" ? appWindow.jellyfinError : appWindow.subsonicError
    readonly property var trackModel: protocol === "jellyfin" ? streamingController.jellyfinModel : streamingController.subsonicModel
    readonly property bool quickConnecting: protocol === "jellyfin" && streamingController.jellyfinQuickConnecting
    readonly property string quickConnectCode: protocol === "jellyfin" ? streamingController.jellyfinQuickConnectCode : ""
    property bool useAppKey: false

    // Kept in Main.qml, since the page is rebuilt on each visit.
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
            albumSortAscending = (metric === "count") ? false : true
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
    property bool trustCert: false
    // The away address shown was saved for the saved server, rather than typed for the one being connected.
    property bool awayAddressSaved: true

    function stateKey(name) {
        return "remote/" + root.protocol + "/" + name
    }

    function loadState() {
        root.activeTab = appSettings.value(stateKey("tab"), "songs")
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

    function loadSavedConnection() {
        const saved = root.streamingController.serverConfigSnapshot()
        if (!serverUrl.text) serverUrl.text = saved[root.protocol + "/url"] || ""
        if (!serverUser.text) serverUser.text = saved[root.protocol + "/username"] || ""
        if (!serverAwayUrl.text) serverAwayUrl.text = saved[root.protocol + "/awayUrl"] || ""
        root.useAppKey = Boolean(saved[root.protocol + "/usesAppKey"])
        root.trustCert = Boolean(saved[root.protocol + "/trustCert"])
    }

    anchors.fill: parent

    Connections {
        target: root.trackModel
        function onRowsInserted() { root.modelRevision++ }
        function onRowsRemoved() { root.modelRevision++ }
        function onModelReset() { root.modelRevision++ }
        function onLayoutChanged() { root.modelRevision++ }
    }

    function setError(msg) {
        if (protocol === "jellyfin") appWindow.jellyfinError = msg
        else appWindow.subsonicError = msg
    }

    // Plain HTTP beyond the home network sends the password as readable text, so it's confirmed first.
    function confirmUnencrypted(action) {
        if (!streamingController.isUnencryptedPublicUrl(serverUrl.text) && !streamingController.isUnencryptedPublicUrl(serverAwayUrl.text))
            return true
        unencryptedConfirm.pendingAction = action
        unencryptedConfirm.open()
        return false
    }

    function saveAwayUrl() {
        // An away address belongs to its server, so connecting a different one doesn't carry it over.
        if (awayAddressSaved && !streamingController.isSavedServer(protocol, serverUrl.text))
            serverAwayUrl.text = ""
        const saved = streamingController.setAwayUrl(protocol, serverAwayUrl.text)
        setError(saved ? "" : qsTr("Check the away address."))
        return saved
    }

    function doConnect(confirmed) {
        if (connecting) return
        const url = serverUrl.text.trim()
        const username = serverUser.text.trim()
        const password = serverPassword.text
        const appKey = serverAppKey.text.trim()
        if (root.useAppKey ? !url || !appKey : !url || !username || !password) {
            setError(root.useAppKey ? qsTr("Enter server URL and app key.") : qsTr("Enter server URL, username, and password."))
            return
        }
        if (!confirmed && !confirmUnencrypted(() => doConnect(true))) return
        if (!saveAwayUrl()) return
        if (root.useAppKey) { appWindow.subsonicConnecting = true; streamingController.connectSubsonicWithKey(url, appKey, root.trustCert); return }
        if (protocol === "jellyfin") { appWindow.jellyfinConnecting = true; streamingController.connectJellyfin(url, username, password, root.trustCert) }
        else { appWindow.subsonicConnecting = true; streamingController.connectSubsonic(url, username, password, root.trustCert) }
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

    function matchesFormatFilter(track) {
        if (!track) return false
        if (formatFilter === "ALL" || !formatFilter) return true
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
        if (!result[name]) result[name] = { name: name, count: 0, track: track, artist: track.artist || "", matches: query.length === 0 }
        const group = result[name]
        group.count++
        if (!group.matches && (name.toLowerCase().includes(query) || (track.artist || "").toLowerCase().includes(query)
                || (track.title || "").toLowerCase().includes(query)))
            group.matches = true
    }

    function groups(field) {
        const result = {}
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
            onFavoriteClicked: if (itemData && itemData.filePath) appWindow.toggleFavorite(itemData.filePath)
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
                { id: "genres", label: qsTr("Genres") },
                { id: "playlists", label: qsTr("Playlists") }
            ]
            current: root.activeTab
            onSelected: id => {
                root.activeTab = id
                if (id !== "songs") root.viewMode = "grid"
            }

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
                onTextChanged: root.setSearchQuery(text)
                onCleared: root.setSearchQuery("")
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
                    if (m === "duration") {
                        const da = a.duration || 0
                        const db = b.duration || 0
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

                EmptyState {
                    anchors.fill: parent
                    visible: !streamingController.remoteLibraryLoading && trackList.count === 0
                    catImage: "qrc:/qt/qml/CassetteCat/assets/01-orange-headphones.png"
                    title: root.searchQuery.length > 0 ? qsTr("No Results") : qsTr("No Tracks Yet")
                    subtitle: root.searchQuery.length > 0 ? qsTr("No tracks match your search") : qsTr("Refresh to pull your %1 library").arg(root.serviceName)
                    actionLabel: root.searchQuery.length > 0 ? qsTr("Clear Search") : qsTr("Refresh Now")
                    onActionClicked: root.searchQuery.length > 0 ? (searchInput.text = "") : streamingController.refreshLibrary()
                }
            }

            LoadingBar {
                anchors.fill: parent
                visible: root.streamingController.remoteLibraryLoading && trackContent.visibleCount === 0
            }

            EmptyState {
                anchors.fill: parent
                visible: !streamingController.remoteLibraryLoading && trackGrid.visible && trackGrid.count === 0
                catImage: "qrc:/qt/qml/CassetteCat/assets/01-orange-headphones.png"
                title: root.activeTab === "playlists" ? qsTr("No Playlists") : (root.searchQuery.length > 0 ? qsTr("No Results") : qsTr("No Tracks Yet"))
                subtitle: root.activeTab === "playlists" ? qsTr("Playlists are not available from this server") : (root.searchQuery.length > 0 ? qsTr("No tracks match your search") : qsTr("Refresh to pull your %1 library").arg(root.serviceName))
                actionLabel: root.activeTab === "playlists" ? qsTr("Refresh Now") : (root.searchQuery.length > 0 ? qsTr("Clear Search") : qsTr("Refresh Now"))
                onActionClicked: root.searchQuery.length > 0 ? (searchInput.text = "") : streamingController.refreshLibrary()
            }
        }
    }

    Item {
        anchors.fill: parent
        visible: !root.connected

        ColumnLayout {
            id: setupForm
            anchors.centerIn: parent
            width: Math.min(parent.width - 80, 440)
            spacing: 14

                RowLayout {
                    spacing: 12

                    LucideIcon {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        icon: root.protocol
                        preserveColor: true
                    }

                    ColumnLayout {
                        spacing: 2

                        OverlineLabel {
                            text: root.serviceLabel
                            color: root.serviceColor
                        }

                        Label {
                            text: qsTr("Connect your server")
                            color: textPrimary
                            font.family: displayFont
                            font.pixelSize: 18
                            font.weight: Font.Bold
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: root.description
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: borderSubtle }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Label { text: qsTr("Server Address"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

                    RefineTextInput {
                        id: serverUrl
                        Layout.fillWidth: true
                        placeholder: root.urlPlaceholder
                        accessibleName: qsTr("Server address")
                        text: { const s = root.streamingController.serverConfigSnapshot(); return s[root.protocol + "/url"] || "" }
                        onSubmitted: (root.useAppKey ? serverAppKey : serverUser).forceActiveFocus()
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Label { text: qsTr("Away Address (optional)"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

                    RefineTextInput {
                        id: serverAwayUrl
                        Layout.fillWidth: true
                        placeholder: "https://music.example.com"
                        accessibleName: qsTr("Away address")
                        text: { const s = root.streamingController.serverConfigSnapshot(); return s[root.protocol + "/awayUrl"] || "" }
                        onEdited: root.awayAddressSaved = false
                        onSubmitted: (root.useAppKey ? serverAppKey : serverUser).forceActiveFocus()
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Used when the address above doesn't answer, such as when you're away from home. CassetteCat switches between them by itself.")
                        color: textSecondary
                        font.family: bodyFont
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.useAppKey
                    spacing: 6

                    Label { text: qsTr("App Key"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

                    RefineTextInput {
                        id: serverAppKey
                        Layout.fillWidth: true
                        placeholder: qsTr("Your app key")
                        accessibleName: qsTr("App key")
                        echoMode: TextInput.Password
                        isPassword: true
                        onSubmitted: root.doConnect()
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Make a key for this computer in your server's settings. CassetteCat keeps the key, never your password, and you can revoke it there at any time.")
                        color: textSecondary
                        font.family: bodyFont
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: !root.useAppKey
                    spacing: 6

                    Label { text: qsTr("Username"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

                    RefineTextInput {
                        id: serverUser
                        Layout.fillWidth: true
                        placeholder: qsTr("Your username")
                        accessibleName: qsTr("Username")
                        text: { const s = root.streamingController.serverConfigSnapshot(); return s[root.protocol + "/username"] || "" }
                        onSubmitted: serverPassword.forceActiveFocus()
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: !root.useAppKey
                    spacing: 6

                    Label { text: qsTr("Password"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

                    RefineTextInput {
                        id: serverPassword
                        Layout.fillWidth: true
                        placeholder: qsTr("Your password")
                        accessibleName: qsTr("Password")
                        echoMode: TextInput.Password
                        isPassword: true
                        onSubmitted: root.doConnect()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    SettingSwitch {
                        id: trustCertSwitch
                        checked: root.trustCert
                        Accessible.name: qsTr("Trust self-signed certificate")
                        onToggled: val => {
                            root.trustCert = val
                            appSettings.setValue("stream/" + root.protocol + "TrustCert", val)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Label {
                            text: qsTr("Trust self-signed certificate")
                            color: textPrimary
                            font.family: bodyFont
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Allow connecting to servers with self-signed or private CA certificates")
                            color: textSecondary
                            font.family: bodyFont
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: root.errorText.length > 0
                    text: root.errorText
                    color: accentText
                    font.family: bodyFont
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                SettingCard {
                    Layout.fillWidth: true
                    visible: root.quickConnecting && root.quickConnectCode.length > 0

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Enter this code in the Jellyfin app")
                            color: textPrimary
                            font.family: bodyFont
                            font.pixelSize: 12
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.quickConnectCode
                            color: root.serviceColor
                            font.family: monoFont
                            font.pixelSize: 28
                            font.weight: Font.Bold
                            horizontalAlignment: Text.AlignHCenter
                        }

                        SettingButton {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Cancel")
                            onClicked: root.streamingController.cancelJellyfinQuickConnect()
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    SettingButton {
                        Layout.preferredWidth: 124
                        Layout.preferredHeight: 40
                        Layout.alignment: Qt.AlignLeft
                        text: root.connecting ? qsTr("Connecting…") : qsTr("Connect")
                        iconName: root.connecting ? "rotate-ccw" : "plug"
                        accessibleName: qsTr("Connect to server")
                        onClicked: root.doConnect()
                    }

                    SettingButton {
                        visible: root.protocol === "jellyfin" && !root.quickConnecting
                        Layout.preferredWidth: 142
                        Layout.preferredHeight: 40
                        text: qsTr("Quick Connect")
                        iconName: "key-round"
                        accessibleName: qsTr("Connect with Jellyfin Quick Connect")
                        onClicked: {
                            const start = () => {
                                if (root.saveAwayUrl()) root.streamingController.startJellyfinQuickConnect(serverUrl.text, root.trustCert)
                            }
                            if (root.confirmUnencrypted(start)) start()
                        }
                    }

                    SettingButton {
                        visible: root.protocol === "subsonic"
                        Layout.preferredHeight: 40
                        text: root.useAppKey ? qsTr("Use Password") : qsTr("Use App Key")
                        iconName: root.useAppKey ? "shield" : "key-round"
                        accessibleName: root.useAppKey ? qsTr("Sign in with a password") : qsTr("Sign in with an app key")
                        onClicked: root.useAppKey = !root.useAppKey
                    }

                    Item { Layout.fillWidth: true }

                    LucideIcon { Layout.preferredWidth: 13; Layout.preferredHeight: 13; icon: "shield"; color: silverDim }

                    Label {
                        text: qsTr("Stored securely in Windows Credential Locker")
                        color: silverDim
                        font.family: bodyFont
                        font.pixelSize: 11
                    }
                }
        }
    }

    LibraryRefineSheet {
        anchors.fill: parent
        isOpen: root.filterOpen
        activeTab: root.activeTab
        currentFilter: root.formatFilter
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
        root.loadSavedConnection()
        root.loadState()
    }

    ConfirmPopup {
        id: disconnectPopup
        title: qsTr("Disconnect %1?").arg(root.serviceName)
        subtitle: qsTr("You will need to sign in again")
        message: qsTr("Your saved login is removed and this server's songs leave your library until you connect again. Nothing is deleted from the server.")
        iconName: "log-out"
        confirmText: qsTr("Disconnect")
        destructive: true
        onConfirmed: streamingController.disconnectServer(root.protocol)
    }

    ConfirmPopup {
        id: unencryptedConfirm
        property var pendingAction: null
        title: qsTr("Connect without encryption?")
        subtitle: ""
        message: qsTr("This address uses plain HTTP and isn't on your home network, so your password and music travel unencrypted. Use an https:// address if your server has one.")
        iconName: "shield"
        confirmText: qsTr("Connect anyway")
        onConfirmed: pendingAction()
    }
}
