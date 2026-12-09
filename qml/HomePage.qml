import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import "RecordCards.js" as RecordCards

Item {
    id: root

    property var appWindow
    property var libraryModel
    property var spotlightTrack
    property var quickPicks: []
    property var heavyRotation: []
    property var recentlyPlayed: []
    property var recentlyAdded: []
    property var forgottenFavs: []
    property var albumsRotation: []
    property var artistsRotation: []
    property string greeting: ""
    property string greetingSubtitle: ""
    property int albumCount: 0
    property int artistCount: 0
    property real initialScrollPosition: 0

    signal scrollPositionChanged(real position)
    AppFlickable {
        id: homeScrollView
        bottomMargin: root.appWindow.pageBottomInset
        anchors.fill: parent
        clip: true
        readonly property real availableWidth: width
        contentWidth: width
        contentHeight: homeContentCol.implicitHeight + 48
        ScrollBar.vertical: AutoHideScrollBar {}

        Component.onCompleted: Qt.callLater(() => {
            homeScrollView.contentY = root.initialScrollPosition
        })

        onContentYChanged: root.scrollPositionChanged(contentY)

        Column {
            id: homeContentCol
            width: homeScrollView.availableWidth
                            spacing: 32
                            topPadding: 24
                            bottomPadding: 36

                            ColumnLayout {
                                x: 32
                                width: homeScrollView.availableWidth - 64
                                spacing: 4

                                OverlineLabel {
                                    text: greeting
                                }

                                Label {
                                    text: greetingSubtitle
                                    color: textPrimary
                                    font.family: displayFont
                                    font.pixelSize: 28
                                    font.weight: Font.Bold
                                    font.letterSpacing: -0.4
                                }

                                Label {
                                    text: root.libraryModel.trackCount
                                        ? [qsTr("%n song(s)", "", root.libraryModel.trackCount), qsTr("%n artist(s)", "", artistCount), qsTr("%n album(s)", "", albumCount)].join(" • ")
                                        : qsTr("Scan a music folder to populate your library")
                                    color: silverDim
                                    font.family: monoFont
                                    font.pixelSize: 11
                                }
                            }

                            Rectangle {
                                x: 32
                                width: homeScrollView.availableWidth - 64
                                height: elsewhereRow.implicitHeight + 24
                                radius: 12
                                color: surfaceCard
                                border.width: 1
                                border.color: borderSubtle
                                visible: !!root.appWindow.queueElsewhere

                                RowLayout {
                                    id: elsewhereRow
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 12
                                    spacing: 12

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        OverlineLabel {
                                            text: root.appWindow.queueElsewhere ? qsTr("Continue from %1").arg(root.appWindow.queueElsewhere.from) : ""
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            readonly property var track: root.appWindow.queueElsewhere ? root.appWindow.queueElsewhere.tracks[root.appWindow.queueElsewhere.index] : null
                                            text: track ? (track.title || track.fileName || "") + (track.artist ? " · " + track.artist : "") : ""
                                            color: textPrimary
                                            font.family: bodyFont
                                            font.pixelSize: 13
                                            elide: Text.ElideRight
                                        }
                                    }

                                    SettingButton {
                                        text: qsTr("Play here")
                                        primary: true
                                        onClicked: root.appWindow.continueQueueElsewhere()
                                    }

                                    SettingButton {
                                        iconName: "x"
                                        accessibleName: qsTr("Dismiss")
                                        onClicked: root.appWindow.queueElsewhere = null
                                    }
                                }
                            }

                            Column {
                                id: rewindCard
                                readonly property var rewind: root.appWindow.homeRewind
                                readonly property string name: !rewind ? ""
                                    : rewind.month < 0 ? "" + rewind.year : Qt.locale().standaloneMonthName(rewind.month, Locale.LongFormat)
                                // Only those here to play; a play synced from the phone can be of a song only it has.
                                readonly property var songs: rewind ? Array.from(rewind.topSongs).filter(row => row.plays > 0 && row.track.filePath)
                                                                          .map(row => row.track) : []
                                x: 32
                                width: homeScrollView.availableWidth - 64
                                spacing: 16
                                visible: !!rewind

                                Rectangle {
                                    width: parent.width
                                    height: rewindRow.implicitHeight + 24
                                    radius: 12
                                    color: surfaceCard
                                    border.width: 1
                                    border.color: borderSubtle

                                    RowLayout {
                                        id: rewindRow
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 12

                                        Cover {
                                            Layout.preferredWidth: 48
                                            Layout.preferredHeight: 48
                                            radius: 8
                                            track: rewindCard.rewind && rewindCard.rewind.topAlbums.length > 0
                                                   ? rewindCard.rewind.topAlbums[0].track : ({})
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            OverlineLabel {
                                                text: qsTr("Your %1 Rewind").arg(rewindCard.name)
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                readonly property int minutes: rewindCard.rewind ? Math.floor(rewindCard.rewind.listenedMs / 60000) : 0
                                                text: qsTr("%n minute(s) of music", "", minutes)
                                                color: textPrimary
                                                font.family: bodyFont
                                                font.pixelSize: 13
                                                elide: Text.ElideRight
                                            }
                                        }

                                        SettingButton {
                                            text: qsTr("Save as Playlist")
                                            iconName: "list-music"
                                            visible: rewindCard.songs.length > 0
                                            onClicked: {
                                                const rewind = rewindCard.rewind
                                                const name = rewind.month < 0 ? qsTr("Cassette Rewind %1").arg(rewind.year)
                                                    : qsTr("Listening Record: %1 %2").arg(Qt.locale().standaloneMonthName(rewind.month, Locale.LongFormat)).arg(rewind.year)
                                                root.appWindow.createPlaylist(name, rewindCard.songs)
                                                root.appWindow.playlistStatus = qsTr("Rewind playlist saved")
                                            }
                                        }

                                        SettingButton {
                                            text: qsTr("Play Rewind")
                                            iconName: "play"
                                            primary: true
                                            accessibleName: qsTr("Play your %1 Rewind").arg(rewindCard.name)
                                            onClicked: {
                                                const rewind = rewindCard.rewind
                                                const shown = RecordCards.rewind(rewind, rewind.month < 0 ? "" + rewind.year
                                                    : RecordCards.monthName(rewind.month, Locale.LongFormat) + " " + rewind.year)
                                                rewindPoster.showCards(shown.cards, shown.options)
                                            }
                                        }

                                        SettingButton {
                                            iconName: "x"
                                            accessibleName: qsTr("Dismiss")
                                            onClicked: root.appWindow.dismissHomeRewind()
                                        }
                                    }
                                }

                                AppListView {
                                    activeFocusOnTab: true
                                    onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
                                    width: parent.width
                                    height: 225
                                    orientation: ListView.Horizontal
                                    spacing: 16
                                    clip: false
                                    visible: rewindCard.songs.length > 0
                                    model: rewindCard.songs

                                    delegate: SongCard {
                                        cardWidth: 150
                                        cardHeight: 225
                                        track: modelData
                                        onClicked: root.appWindow.startPlayback(rewindCard.songs, index, false)
                                    }
                                }
                            }

                            Rectangle {
                                id: heroCard
                                readonly property var heroTrack: spotlightTrack || root.libraryModel.firstPlayableTrack()
                                readonly property real cornerRadius: (typeof window !== "undefined" && window.albumArtRadius !== undefined) ? window.albumArtRadius : 12
                                x: 32
                                width: homeScrollView.availableWidth - 64
                                height: 150
                                radius: cornerRadius
                                color: surfaceCard
                                visible: root.libraryModel.trackCount > 0
                                layer.enabled: true
                                layer.effect: MultiEffect {
                                    maskEnabled: true
                                    maskSource: heroMask
                                }

                                Item {
                                    id: heroMask
                                    anchors.fill: parent
                                    layer.enabled: true
                                    visible: false
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: heroCard.cornerRadius
                                        color: "white"
                                    }
                                }

                                // Blurred small and scaled up, so the blur works on a 200px texture
                                // instead of one the size of the card.
                                Cover {
                                    anchors.centerIn: parent
                                    width: 200
                                    height: 200
                                    scale: parent.width * 1.2 / width
                                    track: heroCard.heroTrack
                                    stableSourceSize: 160
                                    layer.enabled: true
                                    layer.smooth: true
                                    layer.effect: MultiEffect {
                                        blurEnabled: true
                                        blur: 1.0
                                        blurMax: 48
                                        saturation: 0.3
                                        brightness: -0.3
                                    }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    gradient: Gradient {
                                        orientation: Gradient.Horizontal
                                        // Dark enough that the text stays readable over the palest cover art.
                                        GradientStop { position: 0.0; color: Qt.alpha(surfaceBase, 0.78) }
                                        GradientStop { position: 1.0; color: Qt.alpha(surfaceBase, 0.88) }
                                    }
                                }

                                MouseArea {
                                    id: heroCardMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.appWindow.shuffleAll()
                                }

                                CoverFrame {
                                    id: heroArt
                                    anchors.left: parent.left
                                    anchors.leftMargin: 20
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 110
                                    height: 110
                                    radius: 10
                                    highlighted: heroCardMouse.containsMouse

                                    Cover {
                                        anchors.fill: parent
                                        track: heroCard.heroTrack
                                        radius: heroArt.radius
                                    }
                                }

                                ColumnLayout {
                                    anchors.left: heroArt.right
                                    anchors.leftMargin: 22
                                    anchors.right: heroShuffleBtn.left
                                    anchors.rightMargin: 20
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4

                                    OverlineLabel {
                                        text: qsTr("Shuffle")
                                        color: textPrimary
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Your whole library, in a new order")
                                        color: "#FFFFFF"
                                        font.family: displayFont
                                        font.pixelSize: 22
                                        font.weight: Font.Bold
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Play something different from %n song(s)", "", root.libraryModel.trackCount)
                                        color: silver
                                        font.family: bodyFont
                                        font.pixelSize: 13
                                        elide: Text.ElideRight
                                    }
                                }

                                TransportButton {
                                    id: heroShuffleBtn
                                    Accessible.name: qsTr("Shuffle library")
                                    anchors.right: parent.right
                                    anchors.rightMargin: 24
                                    anchors.verticalCenter: parent.verticalCenter
                                    buttonSize: 52
                                    iconName: "shuffle"
                                    accented: true
                                    iconColor: recordRed
                                    onClicked: root.appWindow.shuffleAll()
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    radius: heroCard.cornerRadius
                                    color: "transparent"
                                    border.width: 1
                                    border.color: heroCardMouse.containsMouse ? borderVariant : borderSubtle
                                }
                            }

                            Repeater {
                                model: root.appWindow.homeSections.filter(section => section.shown)

                                Loader {
                                    required property var modelData
                                    // An empty section is left out, so the column leaves no gap for it. That's decided here, from the section's
                                    // data, because a section's own visibility can't be read once the Loader has hidden it.
                                    visible: ({
                                        startHere: root.quickPicks.length > 0,
                                        heavyRotation: root.heavyRotation.length > 0,
                                        recentlyPlayed: root.recentlyPlayed.length > 0,
                                        recentlyAdded: root.recentlyAdded.length > 0,
                                        forgottenFavorites: root.forgottenFavs.length > 0,
                                        albums: root.albumsRotation.length > 0,
                                        artists: root.artistsRotation.length > 0
                                    })[modelData.id] === true
                                    sourceComponent: ({
                                        startHere: startHereSection,
                                        heavyRotation: heavyRotationSection,
                                        recentlyPlayed: recentlyPlayedSection,
                                        recentlyAdded: recentlyAddedSection,
                                        forgottenFavorites: forgottenFavoritesSection,
                                        albums: albumsSection,
                                        artists: artistsSection
                                    })[modelData.id] || null
                                }
                            }

                            Component {
                                id: startHereSection

                                Column {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    spacing: 16

                                    HomeSectionHeader {
                                        title: qsTr("Start here")
                                        subtitle: qsTr("Handpicked from your library")
                                        onPlayClicked: {
                                            if (quickPicks.length > 0) root.appWindow.playTrack(quickPicks[0])
                                        }
                                        onShuffleClicked: {
                                            root.appWindow.refreshHomeRecommendations()
                                            if (quickPicks.length > 0) root.appWindow.playTrack(quickPicks[0])
                                        }
                                    }

                                    AppListView {
                                        width: parent.width
                                        activeFocusOnTab: true
                                        onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
                                        height: 225
                                        orientation: ListView.Horizontal
                                        spacing: 16
                                        clip: false
                                        reuseItems: true
                                        model: quickPicks

                                        delegate: HomeSongCard {
                                            track: modelData
                                            onClicked: root.appWindow.playTrack(modelData)
                                        }
                                    }
                                }
                            }

                            Component {
                                id: heavyRotationSection

                                Column {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    spacing: 16

                                    HomeSectionHeader {
                                        title: qsTr("Heavy Rotation")
                                        subtitle: qsTr("Your most played tracks")
                                        onPlayClicked: {
                                            if (heavyRotation.length > 0) root.appWindow.playTrack(heavyRotation[0])
                                        }
                                        onShuffleClicked: root.appWindow.shuffleAll()
                                    }

                                    AppListView {
                                        width: parent.width
                                        activeFocusOnTab: true
                                        onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
                                        height: 225
                                        orientation: ListView.Horizontal
                                        spacing: 16
                                        clip: false
                                        reuseItems: true
                                        model: heavyRotation

                                        delegate: HomeSongCard {
                                            track: modelData
                                            onClicked: root.appWindow.playTrack(modelData)
                                        }
                                    }
                                }
                            }

                            Component {
                                id: recentlyPlayedSection

                                HomeTrackShelf {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    title: qsTr("Recently Played")
                                    subtitle: qsTr("Continue where you left off")
                                    tracks: recentlyPlayed
                                    onTrackSelected: track => root.appWindow.playTrack(track)
                                    onShuffleSelected: root.appWindow.shufflePlayback(recentlyPlayed)
                                }
                            }

                            Component {
                                id: recentlyAddedSection

                                HomeTrackShelf {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    title: qsTr("Recently Added")
                                    subtitle: qsTr("New to your library")
                                    tracks: recentlyAdded
                                    onTrackSelected: track => root.appWindow.playTrack(track)
                                    onShuffleSelected: root.appWindow.shufflePlayback(recentlyAdded)
                                }
                            }

                            Component {
                                id: forgottenFavoritesSection

                                HomeTrackShelf {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    title: qsTr("Forgotten Favorites")
                                    subtitle: qsTr("Liked tracks waiting for another spin")
                                    tracks: forgottenFavs
                                    onTrackSelected: track => root.appWindow.playTrack(track)
                                    onShuffleSelected: root.appWindow.shufflePlayback(forgottenFavs)
                                }
                            }

                            Component {
                                id: albumsSection

                                Column {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    spacing: 16

                                    HomeSectionHeader {
                                        title: qsTr("Albums in Rotation")
                                        subtitle: qsTr("%n album(s) in your library", "", albumCount)
                                        onPlayClicked: {
                                            if (albumsRotation.length > 0) root.appWindow.playTrack(albumsRotation[0].track)
                                        }
                                        onShuffleClicked: root.appWindow.shuffleAll()
                                    }

                                    AppListView {
                                        width: parent.width
                                        activeFocusOnTab: true
                                        onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
                                        height: 225
                                        orientation: ListView.Horizontal
                                        spacing: 16
                                        clip: false
                                        reuseItems: true
                                        model: albumsRotation

                                        delegate: AlbumCard {
                                            cardWidth: 150
                                            cardHeight: 225
                                            name: modelData.name
                                            count: modelData.count
                                            track: modelData.track
                                            onClicked: root.appWindow.openCatalogDetail("album", modelData.name, modelData.track)
                                        }
                                    }
                                }
                            }

                            Component {
                                id: artistsSection

                                Column {
                                    x: 32
                                    width: homeScrollView.availableWidth - 64
                                    spacing: 16

                                    HomeSectionHeader {
                                        title: qsTr("Artists")
                                        subtitle: qsTr("%n artist(s) in your library", "", artistCount)
                                        onPlayClicked: {
                                            if (artistsRotation.length > 0) root.appWindow.playTrack(artistsRotation[0].track)
                                        }
                                        onShuffleClicked: root.appWindow.shuffleAll()
                                    }

                                    AppListView {
                                        width: parent.width
                                        activeFocusOnTab: true
                                        onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
                                        height: 195
                                        orientation: ListView.Horizontal
                                        spacing: 16
                                        clip: false
                                        reuseItems: true
                                        model: artistsRotation

                                        delegate: ArtistCard {
                                            cardWidth: 120
                                            cardHeight: 185
                                            name: modelData.name
                                            count: modelData.count
                                            track: modelData.track
                                            onClicked: root.appWindow.openCatalogDetail("artist", modelData.name, modelData.track)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    AutoScroller {
                        id: homeAutoScroller
                        targetView: homeScrollView
                    }

                    MouseArea {
                        anchors.fill: homeScrollView
                        acceptedButtons: Qt.MiddleButton
                        cursorShape: Qt.ArrowCursor
                        z: 9998
                        onPressed: mouse => {
                            if (mouse.button === Qt.MiddleButton) {
                                if (homeAutoScroller.active) homeAutoScroller.stop()
                                else homeAutoScroller.start(mouse.x, mouse.y)
                            }
                }
                        }

    ListeningRecordPoster {
        id: rewindPoster
        appWindow: root.appWindow
    }
                            }
