import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Rectangle {
    id: root
    property var appWindow
    property string mode: "artist"
    property string title: ""
    property var tracks: []
    property var heroTrack: ({})
    property string artistImageUrl: ""
    property string artistBio: ""
    property string albumBio: ""
    readonly property bool artistDetail: mode === "artist"
    readonly property bool albumDetail: mode === "album"
    readonly property bool featuredDetail: artistDetail || albumDetail
    // A playlist the user made, which can be exported or saved elsewhere; smart playlists can't.
    readonly property var customPlaylist: mode === "playlist"
        ? (appWindow.playlists || []).find(p => p.id === appWindow.catalogDetailKey && !Array.isArray(p.rules)) || null
        : null
    readonly property int totalSeconds: tracks.reduce((total, track) => total + (track.durationSeconds || 0), 0)
    readonly property string durationText: totalSeconds > 3600
        ? qsTr("%1h %2m").arg(Math.floor(totalSeconds / 3600)).arg(Math.floor((totalSeconds % 3600) / 60))
        : qsTr("%1 min").arg(Math.floor(totalSeconds / 60))
    readonly property var albumGroups: {
        const groups = Object.create(null)
        tracks.forEach(track => {
            const name = track.album || "Unknown Album"
            const key = library.albumKey(track) || name
            if (!groups[key]) groups[key] = { name: name, track: track, count: 0, year: 0 }
            groups[key].count++
            groups[key].year = Math.max(groups[key].year, track.year || 0)
        })
        const list = Object.keys(groups).map(key => groups[key])
        list.sort((a, b) => (b.year - a.year) || root.appWindow.compareSortKey(a.name, b.name))
        return list
    }
    readonly property bool uniformFormat: tracks.every(track => track.format === tracks[0].format)
    readonly property bool filterable: featuredDetail
    // A photo header is always dark with light text.
    readonly property bool photoHeader: artistDetail && artistPhotoReady && artistImageUrl !== ""
    property bool artistPhotoReady: false
    readonly property color heroScrim: photoHeader ? "#000000" : surfaceDeep
    readonly property bool headingScrolledAway: scrollView.contentY - scrollView.originY > 200
    property bool bioExpanded: false
    property string trackFilter: ""
    property string trackSort: "album"
    readonly property var shownTracks: {
        const needle = trackFilter.trim().toLowerCase()
        const found = needle ? tracks.filter(track => [track.title, track.artist].some(text => (text || "").toLowerCase().includes(needle)))
                             : tracks.slice()
        if (trackSort === "title") found.sort((a, b) => root.appWindow.compareSortKey(a.title || "", b.title || ""))
        else if (trackSort === "length") found.sort((a, b) => (a.durationSeconds || 0) - (b.durationSeconds || 0))
        return found
    }

    component BioToggle: ButtonBase {
        implicitWidth: bioToggleLabel.implicitWidth
        implicitHeight: bioToggleLabel.implicitHeight
        Accessible.name: root.bioExpanded ? qsTr("Show less") : qsTr("Show more")
        onClicked: root.bioExpanded = !root.bioExpanded

        Label {
            id: bioToggleLabel
            text: root.bioExpanded ? qsTr("Less") : qsTr("More")
            color: parent.isHovered ? root.appWindow.textStrong : root.appWindow.textPrimary
            font.family: root.appWindow.bodyFont
            font.pixelSize: 13
            font.weight: Font.DemiBold
            font.underline: parent.isHovered
        }
    }

    signal backRequested()
    signal albumRequested(string name, var track)

    function loadArtistProfile() {
        if (!visible || !artistDetail || !title) return
        artistImageUrl = ""
        artistBio = ""
        const cached = services.getArtistImage(title)
        if (cached && cached.length > 0) {
            artistImageUrl = cached
        } else {
            services.fetchArtistImage(title)
        }
        services.fetchArtistBio(title)
    }

    function loadAlbumProfile() {
        if (!visible || !albumDetail || !title) return
        albumBio = ""
        services.fetchAlbumBio(title, heroTrack ? heroTrack.artist || "" : "")
    }

    function loadDetailProfile() {
        if (artistDetail) loadArtistProfile()
        else if (albumDetail) loadAlbumProfile()
    }

    Component.onCompleted: loadDetailProfile()
    onVisibleChanged: if (visible) loadDetailProfile()
    // An artist and their self-titled album share a title, so a mode change also restarts.
    function showNewDetail() {
        bioExpanded = false
        trackFilter = ""
        trackSort = "album"
        scrollView.positionViewAtBeginning()
        loadDetailProfile()
    }
    onModeChanged: showNewDetail()
    onTitleChanged: showNewDetail()
    onHeroTrackChanged: if (albumDetail) loadAlbumProfile()

    Connections {
        target: services
        function onArtistImageLoaded(artist, imageUrl) {
            if (root.visible && root.artistDetail && artist.trim().toLowerCase() === root.title.trim().toLowerCase()) {
                root.artistImageUrl = imageUrl
            }
        }
        function onArtistBioLoaded(artist, bio) {
            if (root.visible && root.artistDetail && artist.trim().toLowerCase() === root.title.trim().toLowerCase()) {
                root.artistBio = bio
            }
        }
        function onAlbumBioLoaded(album, bio) {
            if (root.visible && root.albumDetail && album.trim().toLowerCase() === root.title.trim().toLowerCase()) {
                root.albumBio = bio
            }
        }
    }

    color: surfaceDeep

    AlbumDetailBody {
        id: scrollView
        anchors.fill: parent
        bottomMargin: root.appWindow.pageBottomInset
        tracks: root.filterable ? root.shownTracks : root.tracks
        albumTracks: root.tracks
        appWindow: root.appWindow
        albumArtist: root.albumDetail ? (root.heroTrack.artist || "") : ""
        showFormatBadge: !(root.albumDetail && root.uniformFormat)
        footer: Column {
            width: scrollView.width
            topPadding: 28
            bottomPadding: 100
            spacing: 8

            Label {
                visible: root.artistDetail && root.artistBio.length > 0
                x: 36
                text: qsTr("About")
                color: root.appWindow.textStrong
                font.family: root.appWindow.displayFont
                font.pixelSize: 21
                font.weight: Font.Bold
                font.letterSpacing: -0.35
            }

            Text {
                id: artistBioText
                visible: root.artistDetail && root.artistBio.length > 0
                x: 36
                width: Math.min(parent.width - 72, 760)
                text: root.artistBio
                color: root.appWindow.textSecondary
                font.family: root.appWindow.bodyFont
                font.pixelSize: 14
                lineHeight: 1.15
                wrapMode: Text.Wrap
                maximumLineCount: root.bioExpanded ? 40 : 4
                elide: Text.ElideRight
            }

            BioToggle {
                x: 36
                visible: artistBioText.visible && (artistBioText.truncated || root.bioExpanded)
            }
        }

        header: Column {
            width: scrollView.width
            spacing: 0

            Item {
                width: parent.width
                height: root.appWindow.catalogTopInset + Math.max(root.albumDetail ? 340 : (root.artistDetail ? (artistPhoto.visible ? Math.min(520, Math.max(380, width * 0.36)) : 260) : 250), heroInfo.implicitHeight + 60)
                clip: true

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: surfaceDock }
                        GradientStop { position: 0.75; color: surfaceBase }
                        GradientStop { position: 1.0; color: surfaceDeep }
                    }
                }

                // Framed near the top to keep the face in view.
                Image {
                    id: artistPhoto
                    visible: root.photoHeader
                    onStatusChanged: root.artistPhotoReady = status === Image.Ready
                    width: parent.width
                    height: Math.max(parent.height, implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0)
                    y: -(height - parent.height) * 0.08
                    source: root.artistDetail ? root.artistImageUrl : ""
                    sourceSize.width: 1600
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                }

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        // Darker at the top so the title bar's buttons read.
                        GradientStop { position: 0.0; color: Qt.alpha(root.heroScrim, root.artistDetail ? 0.5 : 0.38) }
                        GradientStop { position: 0.25; color: Qt.alpha(root.heroScrim, root.artistDetail ? 0.1 : 0.52) }
                        GradientStop { position: 0.75; color: Qt.alpha(root.heroScrim, 0.82) }
                        GradientStop { position: 1.0; color: root.heroScrim }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: Qt.alpha(root.appWindow.textStrong, 0.09)
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 36
                    anchors.rightMargin: 36
                    anchors.topMargin: root.appWindow.catalogTopInset + (root.featuredDetail ? 26 : 20)
                    anchors.bottomMargin: root.featuredDetail ? 24 : 20
                    spacing: root.featuredDetail ? 32 : 24

                    Item {
                        id: heroPortraitItem
                        visible: !root.artistDetail
                        Layout.preferredWidth: root.albumDetail ? 280 : 160
                        Layout.preferredHeight: width
                        Layout.alignment: Qt.AlignVCenter

                        Rectangle {
                            anchors.fill: parent
                            radius: (typeof window !== "undefined" && window.albumArtRadius !== undefined) ? window.albumArtRadius : 16
                            color: surfaceCard
                            clip: true
                            border.width: root.featuredDetail ? 2 : 1.5
                            border.color: Qt.alpha(root.appWindow.textStrong, 0.19)

                            Cover {
                                anchors.fill: parent
                                track: root.heroTrack
                                radius: parent.radius
                                fillMode: Image.PreserveAspectCrop
                            }
                        }

                        HoverHandler { id: heroCoverHover }

                        PressDepthIconButton {
                            visible: root.albumDetail && heroCoverHover.hovered
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.rightMargin: 8
                            anchors.bottomMargin: 8
                            z: 2
                            boxSize: 32
                            iconSize: 15
                            iconName: "disc"
                            tint: root.appWindow.textPrimary
                            tooltipText: qsTr("Change cover art")
                            onClicked: root.appWindow.openCoverSearch(root.title, root.heroTrack.artist || "", root.heroTrack.filePath || "")
                        }

                    }

                    ColumnLayout {
                        id: heroInfo
                        Layout.fillWidth: true
                        Layout.alignment: root.artistDetail ? Qt.AlignBottom : Qt.AlignVCenter
                        spacing: 6

                        OverlineLabel {
                            text: root.artistDetail ? qsTr("Artist") : (root.albumDetail ? qsTr("Album") : root.mode)
                            // The photo is always darkened, so the light-page accent wouldn't read.
                            color: root.photoHeader ? "#C4C4C0" : accentText
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.title
                            color: root.photoHeader ? "#FFFFFF" : root.appWindow.textStrong
                            font.family: root.appWindow.displayFont
                            font.pixelSize: root.featuredDetail ? 46 : 36
                            font.weight: Font.Bold
                            font.letterSpacing: -0.8
                            lineHeight: 0.95
                            wrapMode: root.featuredDetail ? Text.Wrap : Text.NoWrap
                            elide: Text.ElideRight
                            maximumLineCount: root.featuredDetail ? 2 : 1
                        }

                        Label {
                            Layout.maximumWidth: parent.width
                            visible: !!(root.albumDetail && root.heroTrack && root.heroTrack.artist)
                            text: root.heroTrack.artist || ""
                            color: artistLinkMouse.containsMouse ? root.appWindow.recordRedHover : textPrimary
                            font.family: root.appWindow.displayFont
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            font.underline: artistLinkMouse.containsMouse
                            elide: Text.ElideRight
                            Accessible.role: Accessible.Link
                            Accessible.name: qsTr("Open artist %1").arg(text)
                            Accessible.onPressAction: root.appWindow.openCatalogDetail("artist", root.heroTrack.artist, root.heroTrack)

                            MouseArea {
                                id: artistLinkMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.appWindow.openCatalogDetail("artist", root.heroTrack.artist, root.heroTrack)
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: {
                                if (root.artistDetail) {
                                    return qsTr("%n song(s)", "", root.tracks.length) + " • " + qsTr("%n album(s)", "", root.albumGroups.length) + " • " + root.durationText
                                }
                                if (root.mode === "genre" || root.mode === "folder") {
                                    return qsTr("%n song(s)", "", root.tracks.length) + " • " + root.durationText
                                }
                                if (root.mode === "playlist") {
                                    return qsTr("%n track(s)", "", root.tracks.length) + " • " + root.durationText
                                }
                                return [root.albumGroups.length ? root.albumGroups[0].year : 0, root.heroTrack.genre, root.heroTrack.format, root.heroTrack.label]
                                    .filter(part => part)
                                    .concat([qsTr("%n track(s)", "", root.tracks.length), root.durationText])
                                    .join(" • ")
                            }
                            color: root.photoHeader ? "#C4C4C0" : root.appWindow.textSecondary
                            font.family: root.appWindow.bodyFont
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }

                        OverlineLabel {
                            Layout.fillWidth: true
                            visible: root.albumDetail && root.albumBio.length > 0
                            text: qsTr("About this album")
                        }

                        Text {
                            id: bioText
                            Layout.fillWidth: true
                            visible: root.albumDetail && root.albumBio.length > 0
                            text: root.albumBio
                            color: root.appWindow.textSecondary
                            font.family: root.appWindow.bodyFont
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                            maximumLineCount: root.bioExpanded ? 12 : 3
                            elide: Text.ElideRight
                        }

                        BioToggle {
                            visible: bioText.visible && (bioText.truncated || root.bioExpanded)
                        }

                        Item { Layout.preferredHeight: 4 }

                        RowLayout {
                            readonly property bool playingHere: player.isPlaying && root.tracks.some(t => t.filePath === player.currentTrack.filePath)
                            spacing: 8

                            SettingButton {
                                text: parent.playingHere ? qsTr("Pause") : qsTr("Play")
                                iconName: parent.playingHere ? "pause" : "play"
                                primary: true
                                enabled: root.tracks.length > 0
                                onClicked: {
                                    if (parent.playingHere) player.togglePlay()
                                    else root.appWindow.startPlayback(root.tracks, 0, player.shuffleEnabled)
                                }
                            }

                            SettingButton {
                                text: qsTr("Shuffle")
                                iconName: "shuffle"
                                enabled: root.tracks.length > 0
                                onClicked: root.appWindow.shufflePlayback(root.tracks)
                            }

                            SettingButton {
                                text: qsTr("Instant Mix")
                                iconName: "audio-lines"
                                enabled: root.tracks.some(track => track.format !== "STREAM")
                                onClicked: {
                                    const counts = root.appWindow.playCounts
                                    const songs = root.tracks.filter(track => track.format !== "STREAM")
                                    const mostPlayed = songs.reduce((best, track) =>
                                        (counts[track.filePath] || 0) > (counts[best.filePath] || 0) ? track : best)
                                    root.appWindow.startInstantMix((counts[mostPlayed.filePath] || 0) > 0
                                        ? mostPlayed : songs[Math.floor(Math.random() * songs.length)])
                                }
                            }

                            SettingButton {
                                visible: root.artistDetail
                                iconName: "image"
                                accessibleName: qsTr("Change artist photo")
                                onClicked: artistPhotoMenu.popup()
                            }

                            SettingButton {
                                visible: root.albumDetail && root.tracks.length > 0
                                iconName: "more-vertical"
                                accessibleName: qsTr("More for this album")
                                onClicked: albumMenu.popup()
                            }

                            SettingButton {
                                visible: root.customPlaylist !== null
                                iconName: "more-vertical"
                                accessibleName: qsTr("More for this playlist")
                                onClicked: playlistMenu.popup()
                            }
                        }
                    }
                }
            }

            Item { width: 1; height: root.artistDetail ? 24 : 4 }

            ArtistDetailBody {
                visible: root.artistDetail
                tracks: root.tracks
                title: root.title
                albumGroups: root.albumGroups
                contentWidth: scrollView.width
                appWindow: root.appWindow
                onAlbumRequested: (name, track) => root.albumRequested(name, track)
            }

            RowLayout {
                visible: root.filterable
                width: scrollView.width
                spacing: 8

                Label {
                    Layout.leftMargin: 36
                    Layout.topMargin: 12
                    visible: root.artistDetail
                    text: qsTr("All Songs")
                    color: root.appWindow.textStrong
                    font.family: root.appWindow.displayFont
                    font.pixelSize: 21
                    font.weight: Font.Bold
                    font.letterSpacing: -0.35
                }

                Item { Layout.fillWidth: true }

                ExpandableSearchBar {
                    Layout.topMargin: 12
                    Layout.bottomMargin: 8
                    expandedWidth: 220
                    placeholder: qsTr("Filter songs...")
                    text: root.trackFilter
                    onTextChanged: root.trackFilter = text
                    onCleared: root.trackFilter = ""
                }

                // Aligned with the song lengths inside each row's padding.
                SettingButton {
                    Layout.rightMargin: 52
                    text: root.trackSort === "title" ? qsTr("Title") : root.trackSort === "length" ? qsTr("Length")
                        : root.albumDetail ? qsTr("Album Order") : qsTr("Default Order")
                    iconName: "arrow-up-down"
                    accessibleName: qsTr("Sort songs, now by %1").arg(text)
                    onClicked: sortMenu.popup()
                }
            }

            Label {
                visible: !root.featuredDetail
                topPadding: 16
                leftPadding: 36
                rightPadding: 36
                bottomPadding: 12
                text: qsTr("Tracklist (%1)").arg(root.tracks.length)
                color: root.appWindow.textStrong
                font.family: root.appWindow.displayFont
                font.pixelSize: 19
                font.weight: Font.Bold
                font.letterSpacing: -0.3
            }
        }
    }

    Menu {
        id: playlistMenu
        implicitWidth: 210
        padding: 6
        background: MenuSurface {}

        AppMenuItem {
            text: qsTr("Export M3U")
            icon.name: "external-link"
            onTriggered: root.appWindow.requestPlaylistExport(root.customPlaylist)
        }

        AppMenuItem {
            visible: root.appWindow.scrobbleListenBrainzConnected && root.appWindow.scrobbleListenBrainzEnabled
                     && !root.appWindow.offlineBlackout
            height: visible ? implicitHeight : 0
            enabled: root.tracks.length > 0 && !!root.customPlaylist
                     && !services.listenBrainzSaving.includes(root.customPlaylist.id)
            text: qsTr("Save to ListenBrainz")
            icon.name: "share-2"
            onTriggered: root.appWindow.saveToListenBrainz(root.customPlaylist)
        }
    }

    Menu {
        id: sortMenu
        implicitWidth: 170
        padding: 6
        background: MenuSurface {}

        Repeater {
            model: [{ value: "album", label: root.albumDetail ? qsTr("Album Order") : qsTr("Default Order") },
                    { value: "title", label: qsTr("Title") }, { value: "length", label: qsTr("Length") }]

            AppMenuItem {
                required property var modelData
                text: modelData.label
                checked: root.trackSort === modelData.value
                onTriggered: root.trackSort = modelData.value
            }
        }
    }

    Menu {
        id: albumMenu
        // Only songs can be favorites, so the heart covers all songs.
        readonly property bool allFavorite: root.tracks.length > 0 && root.tracks.every(track => root.appWindow.isFavorite(track.filePath))
        implicitWidth: 210
        padding: 6
        background: MenuSurface {}

        AppMenuItem {
            text: qsTr("Add to Queue")
            icon.name: "list"
            onTriggered: root.tracks.forEach(track => root.appWindow.appendToQueue(track))
        }

        AppMenuItem {
            text: albumMenu.allFavorite ? qsTr("Remove Songs from Favorites") : qsTr("Favorite All Songs")
            icon.name: "heart"
            onTriggered: root.appWindow.setFavorites(root.tracks.map(track => track.filePath), !albumMenu.allFavorite)
        }

        AppMenuItem {
            text: qsTr("Change Cover Art")
            icon.name: "disc"
            onTriggered: root.appWindow.openCoverSearch(root.title, root.heroTrack.artist || "", root.heroTrack.filePath || "")
        }
    }

    Menu {
        id: artistPhotoMenu
        implicitWidth: 200
        padding: 6
        background: MenuSurface {}

        AppMenuItem {
            text: qsTr("Choose Photo…")
            icon.name: "image"
            onTriggered: artistPhotoDialog.open()
        }

        AppMenuItem {
            text: qsTr("Find Again")
            icon.name: "refresh-cw"
            onTriggered: services.findArtistImageAgain(root.title)
        }

        AppMenuItem {
            text: qsTr("Show No Photo")
            icon.name: "eye-off"
            onTriggered: services.hideArtistImage(root.title)
        }
    }

    FileDialog {
        id: artistPhotoDialog
        title: qsTr("Choose a photo of %1").arg(root.title)
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp)")]
        onAccepted: if (!services.chooseArtistImage(root.title, selectedFile))
            root.appWindow.playlistStatus = qsTr("Couldn't use that picture")
    }
}
