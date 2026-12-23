import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property var appWindow

    // Each list reads the whole library after every play, so they're only worked out while open.
    readonly property bool shown: StackLayout.isCurrentItem
    // Closing empties the lists, so their places are kept here.
    property real gridY: 0
    property real listY: 0
    // Only reopening restores the place; new results start at the top.
    property bool reopening: false
    onShownChanged: {
        if (!shown) reopening = true
        else Qt.callLater(() => reopening = false)
    }

    // availableTracks() is a plain function, so libraryRevision refreshes these after a rescan.
    readonly property var favoritesTracks: {
        if (!root.shown) return []
        root.appWindow.libraryRevision
        root.appWindow.favoriteTracks
        return root.appWindow.playlistTracks("Favorites")
    }
    readonly property var mostPlayedTracks: {
        if (!root.shown) return []
        root.appWindow.libraryRevision
        root.appWindow.playCounts
        return root.appWindow.playlistTracks("Most Played")
    }
    readonly property var recentlyAddedTracks: root.appWindow.recentlyAdded || []
    readonly property var neverPlayedTracks: {
        if (!root.shown) return []
        root.appWindow.libraryRevision
        root.appWindow.playCounts
        return root.appWindow.playlistTracks("Never Played")
    }

    readonly property var allPlaylists: {
        if (!root.shown) return []
        root.appWindow.libraryRevision
        root.appWindow.favoriteTracks
        root.appWindow.seenAt
        const smart = [
            {
                id: "smart_favorites",
                key: "Favorites",
                name: qsTr("Favorites"),
                isSmart: true,
                tracks: root.favoritesTracks
            },
            {
                id: "smart_most_played",
                key: "Most Played",
                name: qsTr("Most Played"),
                isSmart: true,
                tracks: root.mostPlayedTracks
            },
            {
                id: "smart_recently_added",
                key: "Recently Added",
                name: qsTr("Recently Added"),
                isSmart: true,
                tracks: root.recentlyAddedTracks
            },
            {
                id: "smart_never_played",
                key: "Never Played",
                name: qsTr("Never Played"),
                isSmart: true,
                tracks: root.neverPlayedTracks
            }
        ]
        const q = (root.appWindow.libSearchQuery || "").toLowerCase().trim()
        const named = p => p.name.toLowerCase().includes(q)
        const custom = (root.appWindow.playlists || []).filter(named).map(p => ({
            id: p.id,
            name: p.name,
            isSmart: Array.isArray(p.rules),
            trackPaths: p.trackPaths,
            tracks: root.appWindow.playlistTracks(p)
        }))
        return smart.filter(named).concat(custom)
    }

    AppGridView {
        id: playlistGrid
        onContentYChanged: if (root.shown && count > 0) root.gridY = contentY
        onCountChanged: if (root.shown && root.reopening && count > 0) contentY = root.gridY
        visible: root.appWindow.libraryViewMode === "grid"
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 8
        bottomMargin: 32 + root.appWindow.pageBottomInset
        clip: true
        model: root.allPlaylists
        readonly property int cols: Math.max(2, Math.floor((width - 8) / 195))
        cellWidth: Math.floor((width - 8) / cols)
        cellHeight: 255
        reuseItems: true
        ScrollBar.vertical: AutoHideScrollBar {}

        delegate: Item {
            width: playlistGrid.cellWidth
            height: 245

            AlbumCard {
                id: albumCard
                anchors.centerIn: parent
                cardWidth: parent.width - 16
                cardHeight: 235
                name: modelData.name
                isAlbum: false
                artist: modelData.isSmart ? qsTr("Smart Playlist") : qsTr("Custom Playlist")
                count: modelData.tracks.length
                track: modelData.tracks.length ? modelData.tracks[0] : ({})
                onClicked: {
                    const hero = modelData.tracks.length ? modelData.tracks[0] : ({})
                    root.appWindow.openCatalogDetail("playlist", modelData.name, hero, modelData.key || modelData.id)
                }

                DropArea {
                    anchors.fill: parent
                    enabled: !modelData.isSmart
                    onEntered: drag => drag.accepted = !!(drag.source && drag.source.track && drag.source.track.format !== "STREAM")
                    onDropped: drop => {
                        if (root.appWindow.addTrackToPlaylist(modelData.id, drop.source.track)) {
                            drop.accepted = true
                        }
                    }
                }
            }
        }
    }

    AppListView {
        id: playlistList
        onContentYChanged: if (root.shown && count > 0) root.listY = contentY
        onCountChanged: if (root.shown && root.reopening && count > 0) contentY = root.listY
        visible: root.appWindow.libraryViewMode !== "grid"
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        bottomMargin: 32 + root.appWindow.pageBottomInset
        clip: true
        model: root.allPlaylists
        spacing: 6
        reuseItems: true
        ScrollBar.vertical: AutoHideScrollBar {}

        delegate: Rectangle {
            id: playlistRow
            required property var modelData

            width: playlistList.width
            height: 58
            radius: 8
            color: playlistMouse.containsMouse ? root.appWindow.surfaceElevated : root.appWindow.surfaceCard
            border.width: playlistDrop.containsDrag ? 1.5 : 1
            border.color: playlistDrop.containsDrag ? root.appWindow.recordRed
                : (playlistMouse.containsMouse ? root.appWindow.borderVariant : root.appWindow.borderSubtle)

            Behavior on color { ColorAnimation { duration: 120 } }
            Behavior on border.color { ColorAnimation { duration: 120 } }

            MouseArea {
                id: playlistMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    const hero = playlistRow.modelData.tracks.length ? playlistRow.modelData.tracks[0] : ({})
                    root.appWindow.openCatalogDetail("playlist", playlistRow.modelData.name, hero,
                                                     playlistRow.modelData.key || playlistRow.modelData.id)
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 12

                Cover {
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 42
                    radius: 6
                    track: playlistRow.modelData.tracks.length ? playlistRow.modelData.tracks[0] : ({})
                    cacheArtwork: true
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Label {
                        Layout.fillWidth: true
                        text: playlistRow.modelData.name
                        color: root.appWindow.textPrimary
                        font.family: root.appWindow.displayFont
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("%n track(s)", "", playlistRow.modelData.tracks.length) + (playlistRow.modelData.isSmart ? " • " + qsTr("Smart") : "")
                        color: root.appWindow.textSecondary
                        font.family: root.appWindow.bodyFont
                        font.pixelSize: 11
                    }
                }

                PressDepthIconButton {
                    boxSize: 30
                    iconSize: 14
                    iconName: "play"
                    tint: root.appWindow.textPrimary
                    tooltipText: qsTr("Play playlist")
                    enabled: playlistRow.modelData.tracks.length > 0
                    onClicked: {
                        if (playlistRow.modelData.isSmart) {
                            root.appWindow.startPlayback(playlistRow.modelData.tracks, 0, false)
                        } else {
                            root.appWindow.playPlaylist(playlistRow.modelData)
                        }
                    }
                }

                PressDepthIconButton {
                    visible: !playlistRow.modelData.isSmart
                    boxSize: 30
                    iconSize: 14
                    iconName: "upload"
                    tint: root.appWindow.silverDim
                    tooltipText: qsTr("Export M3U")
                    onClicked: root.appWindow.requestPlaylistExport(playlistRow.modelData)
                }

                PressDepthIconButton {
                    visible: !playlistRow.modelData.isSmart && root.appWindow.scrobbleListenBrainzConnected
                             && root.appWindow.scrobbleListenBrainzEnabled && !root.appWindow.offlineBlackout
                    enabled: playlistRow.modelData.tracks.length > 0
                             && !services.listenBrainzSaving.includes(playlistRow.modelData.id)
                    boxSize: 30
                    iconSize: 14
                    iconName: "share-2"
                    tint: root.appWindow.silverDim
                    tooltipText: qsTr("Save to ListenBrainz")
                    onClicked: root.appWindow.saveToListenBrainz(playlistRow.modelData)
                }

                PressDepthIconButton {
                    visible: !playlistRow.modelData.key
                    boxSize: 30
                    iconSize: 14
                    iconName: "x"
                    tint: root.appWindow.silverDim
                    tooltipText: qsTr("Delete playlist")
                    onClicked: root.appWindow.deletePlaylist(playlistRow.modelData.id)
                }
            }

            DropArea {
                id: playlistDrop
                anchors.fill: parent
                enabled: !playlistRow.modelData.isSmart
                onEntered: drag => drag.accepted = !!(drag.source && drag.source.track && drag.source.track.format !== "STREAM")
                onDropped: drop => {
                    if (root.appWindow.addTrackToPlaylist(playlistRow.modelData.id, drop.source.track)) {
                        drop.accepted = true
                    }
                }
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        visible: root.allPlaylists.length === 0
        catImage: "qrc:/qt/qml/CassetteCat/assets/02-black-cat-cassette.png"
        title: qsTr("No Playlists Found")
        subtitle: qsTr("No playlists match \"%1\"").arg(root.appWindow.libSearchQuery)
        actionLabel: qsTr("Clear Search")
        onActionClicked: root.appWindow.libSearchQuery = ""
    }
}
