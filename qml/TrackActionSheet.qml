import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

BottomSheet {
    id: root

    property var track: ({})
    maxWidth: 520
    maxHeight: Math.min(parent ? parent.height - 40 : 580, 620)

    signal openMetadataEditor(var targetTrack)

    function openFor(targetTrack) {
        track = targetTrack || ({})
        isOpen = true
    }

    onClosed: isOpen = false

    readonly property bool isTrackFavorite: {
        if (!track || !track.filePath || !root.appWindow) return false
        return root.appWindow.isFavorite(track.filePath)
    }

    component ActionItem: Rectangle {
        id: itemRoot
        property string iconName: ""
        property color iconColor: root.appWindow.textSecondary
        property string titleText: ""
        property string subtitleText: ""
        signal clicked()

        Layout.fillWidth: true
        Layout.preferredHeight: subtitleText.length > 0 ? 50 : 40
        radius: 8
        color: itemMouse.containsMouse || activeFocus ? root.appWindow.surfaceCardHover : "transparent"
        activeFocusOnTab: true
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier
        Keys.onSpacePressed: clicked()
        Accessible.role: Accessible.Button
        Accessible.name: titleText
        Accessible.onPressAction: clicked()

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 14

            LucideIcon {
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                icon: itemRoot.iconName
                color: itemRoot.iconColor
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Label {
                    Layout.fillWidth: true
                    text: itemRoot.titleText
                    color: root.appWindow.textPrimary
                    font.family: root.appWindow.bodyFont
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }

                Label {
                    Layout.fillWidth: true
                    visible: itemRoot.subtitleText.length > 0
                    text: itemRoot.subtitleText
                    color: root.appWindow.textSecondary
                    font.family: root.appWindow.bodyFont
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }
        }

        MouseArea {
            id: itemMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: itemRoot.clicked()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 2
        Layout.bottomMargin: 8
        spacing: 14

        Cover {
            Layout.preferredWidth: 56
            Layout.preferredHeight: 56
            track: root.track
            radius: 8
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                Layout.fillWidth: true
                text: root.track ? (root.track.title || root.track.fileName || qsTr("Unknown Track")) : qsTr("No Track")
                color: root.appWindow.textPrimary
                font.family: root.appWindow.displayFont
                font.pixelSize: 16
                font.weight: Font.Bold
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                text: root.track ? [root.track.artist || qsTr("Unknown Artist"), root.track.album].filter(part => part).join(" • ") : ""
                color: root.appWindow.textSecondary
                font.family: root.appWindow.bodyFont
                font.pixelSize: 13
                elide: Text.ElideRight
            }
        }

        TransportButton {
            Accessible.name: qsTr("Close")
            buttonSize: 32
            iconName: "x"
            tooltipText: qsTr("Close")
            onClicked: root.close()
        }
    }

    SettingDivider { Layout.fillWidth: true }

    AppFlickable {
        id: actionsFlick
        Layout.fillWidth: true
        // Whatever the sheet's own margins and the header above leave of its tallest height.
        Layout.preferredHeight: Math.min(actionsColumn.implicitHeight, root.maxHeight - 40 - parent.y - y)
        contentHeight: actionsColumn.implicitHeight
        clip: true
        pixelAligned: true

        ScrollBar.vertical: AutoHideScrollBar {}

        ColumnLayout {
            id: actionsColumn
            width: actionsFlick.width
            spacing: 0

            Item { Layout.preferredHeight: 6 }

            ActionItem {
                iconName: "list"
                titleText: qsTr("Play Next")
                onClicked: {
                    root.close()
                    root.appWindow.insertTrackNext(root.track)
                }
            }

            ActionItem {
                readonly property bool stops: !!(root.appWindow.instantMixSeed && root.track
                                                 && root.track.filePath === player.currentTrack.filePath)
                iconName: "audio-lines"
                titleText: stops ? qsTr("Stop Instant Mix") : qsTr("Instant Mix")
                visible: !!(root.track && root.track.filePath) && root.track.format !== "STREAM"
                onClicked: {
                    root.close()
                    if (stops) root.appWindow.instantMixSeed = null
                    else root.appWindow.startInstantMix(root.track)
                }
            }

            ActionItem {
                iconName: "list-music"
                titleText: qsTr("Add to Queue")
                onClicked: {
                    root.close()
                    root.appWindow.appendToQueue(root.track)
                }
            }

            ActionItem {
                iconName: "plus"
                titleText: qsTr("Add to Playlist")
                visible: !!(root.track && root.track.filePath) && root.track.format !== "STREAM"
                onClicked: playlistMenu.popup()

                PlaylistPickerMenu {
                    id: playlistMenu
                    appWindow: root.appWindow
                    track: root.track
                }
            }

            ActionItem {
                iconName: "heart"
                iconColor: root.isTrackFavorite ? root.appWindow.recordRed : root.appWindow.textSecondary
                titleText: root.isTrackFavorite ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
                visible: !!(root.track && root.track.filePath)
                onClicked: root.appWindow.toggleFavorite(root.track.filePath)
            }

            SettingDivider { Layout.fillWidth: true; Layout.topMargin: 6; Layout.bottomMargin: 6 }

            Repeater {
                id: artistItems
                model: root.track && root.track.artist ? library.artistNames(root.track.artist) : []

                ActionItem {
                    required property string modelData
                    iconName: "mic"
                    titleText: artistItems.count > 1 ? qsTr("Go to %1").arg(modelData) : qsTr("Go to Artist")
                    subtitleText: artistItems.count > 1 ? "" : modelData
                    onClicked: {
                        root.close()
                        root.appWindow.openCatalogDetail("artist", modelData, root.track)
                    }
                }
            }

            ActionItem {
                iconName: "disc"
                titleText: qsTr("Go to Album")
                subtitleText: root.track ? (root.track.album || "") : ""
                visible: !!(root.track && root.track.album)
                onClicked: {
                    root.close()
                    root.appWindow.openCatalogDetail("album", root.track.album, root.track)
                }
            }

            SettingDivider { Layout.fillWidth: true; Layout.topMargin: 6; Layout.bottomMargin: 6 }

            ActionItem {
                iconName: "image"
                titleText: qsTr("Search Cover Art")
                visible: !!(root.track && (root.track.album || root.track.title))
                onClicked: {
                    root.close()
                    root.appWindow.openCoverSearch(root.track.album || root.track.title, root.track.artist || "", root.track.filePath || "")
                }
            }

            ActionItem {
                iconName: "pencil"
                titleText: qsTr("Edit Metadata")
                visible: !!(root.track && root.track.filePath && !root.track.remoteId && !String(root.track.filePath).startsWith("http"))
                onClicked: {
                    root.close()
                    root.openMetadataEditor(root.track)
                }
            }

            ActionItem {
                iconName: "folder"
                titleText: qsTr("Show in Folder")
                visible: !!(root.track && root.track.filePath && !root.track.remoteId && !String(root.track.filePath).startsWith("http"))
                onClicked: {
                    root.close()
                    appSettings.showInFolder(root.track.filePath)
                }
            }

            ActionItem {
                iconName: "copy"
                titleText: qsTr("Copy Title")
                onClicked: {
                    root.close()
                    appSettings.copyToClipboard(root.track.title || root.track.fileName || "")
                }
            }

            Item { Layout.preferredHeight: 6 }
        }
    }
}
