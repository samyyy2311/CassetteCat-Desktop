import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: root

    required property var appWindow
    property string targetAlbum: ""
    property string targetArtist: ""
    property string targetFilePath: ""
    property bool searchLoading: false
    property string errorText: ""
    property bool applyingCover: false
    property var searchResults: []

    maxWidth: 680
    height: Math.min(parent.height - 60, 600)
    padding: 0

    function openFor(album, artist, filePath) {
        targetAlbum = album || ""
        targetArtist = artist || ""
        targetFilePath = filePath || ""
        albumInput.text = targetAlbum
        artistInput.text = targetArtist
        searchResults = []
        applyingCover = false
        open()
        triggerSearch()
    }

    function triggerSearch() {
        if (!albumInput.text.trim().length) return
        searchLoading = true
        errorText = ""
        services.searchAlbumCovers(albumInput.text.trim(), artistInput.text.trim())
    }

    Connections {
        target: services
        function onCoverSearchResultsReady(results) {
            root.searchLoading = false
            root.searchResults = results
        }
        function onCoverSearchFailed(error) {
            if (!root.searchLoading && !root.applyingCover) return
            root.searchLoading = false
            root.applyingCover = false
            root.errorText = error
        }
        function onCoverApplied(album, artist, artworkPath, filePath) {
            // A library check applies covers too.
            if (!root.applyingCover || filePath !== root.targetFilePath) return
            if (root.appWindow.embedCoversInFiles) {
                // A chosen cover is the whole album's, so every local song of it gets it in its file.
                const sameText = (a, b) => String(a || "").trim().toLowerCase() === String(b || "").trim().toLowerCase()
                const paths = root.appWindow.availableTracks()
                    .filter(track => !track.remoteId && (track.filePath === filePath
                            || (album && sameText(track.album, album) && (!artist || sameText(track.artist, artist)))))
                    .map(track => track.filePath)
                library.embedArtwork(paths, artworkPath)
            }
            root.applyingCover = false
            root.close()
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 18
            Layout.topMargin: 16
            Layout.bottomMargin: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    text: root.searchLoading ? qsTr("Searching artwork…") : qsTr("Choose album cover")
                    color: textPrimary
                    font.family: displayFont
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }

                Label {
                    Layout.fillWidth: true
                    text: root.targetAlbum.length ? (root.targetAlbum + (root.targetArtist.length ? " • " + root.targetArtist : "")) : qsTr("Search online album artwork")
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            TransportButton {
                Accessible.name: qsTr("Close")
                buttonSize: 30
                iconName: "x"
                onClicked: root.close()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 12
            spacing: 10

            RefineTextInput {
                id: albumInput
                Layout.fillWidth: true
                placeholder: qsTr("Album title")
                onSubmitted: root.triggerSearch()
            }

            RefineTextInput {
                id: artistInput
                Layout.preferredWidth: 160
                placeholder: qsTr("Artist (optional)")
                onSubmitted: root.triggerSearch()
            }

            TransportButton {
                Accessible.name: qsTr("Search")
                buttonSize: 36
                iconName: "search"
                accented: true
                onClicked: root.triggerSearch()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 12
            spacing: 10

            Label {
                Layout.fillWidth: true
                text: qsTr("Also save the cover into the music files, so other apps show it")
                color: textSecondary
                font.family: bodyFont
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            SettingSwitch {
                Accessible.name: qsTr("Also save the cover into the music files")
                checked: root.appWindow.embedCoversInFiles
                onToggled: value => root.appWindow.embedCoversInFiles = value
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 8
            visible: !root.searchLoading && root.searchResults.length > 0

            Label {
                Layout.fillWidth: true
                text: root.errorText || qsTr("%n artwork(s) found", "", root.searchResults.length)
                color: accentText
                font.family: monoFont
                font.pixelSize: 10
                font.weight: Font.Bold
            }

            Label {
                text: qsTr("Select a cover to apply")
                color: silverDim
                font.family: bodyFont
                font.pixelSize: 10
            }

        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Item {
                anchors.centerIn: parent
                visible: root.searchLoading
                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 8
                    Label {
                        text: qsTr("Searching catalog for covers…")
                        color: textSecondary
                        font.family: displayFont
                        font.pixelSize: 13
                        Layout.alignment: Qt.AlignHCenter
                    }
                }
            }

            Item {
                anchors.centerIn: parent
                visible: !root.searchLoading && root.searchResults.length === 0
                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 6
                    Label {
                        text: root.errorText || qsTr("No album covers found")
                        color: textPrimary
                        font.family: displayFont
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        Layout.alignment: Qt.AlignHCenter
                    }
                    Label {
                        text: qsTr("Try refining the album title or artist above.")
                        color: textSecondary
                        font.family: bodyFont
                        font.pixelSize: 12
                        Layout.alignment: Qt.AlignHCenter
                    }
                }
            }

            AppGridView {
                id: grid
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.bottomMargin: 16
                visible: !root.searchLoading && root.searchResults.length > 0
                cellWidth: Math.max(140, Math.floor((grid.width - 4) / 4))
                cellHeight: cellWidth + 58
                clip: true
                model: root.searchResults
                reuseItems: true
                ScrollBar.vertical: AutoHideScrollBar {}

                delegate: Item {
                    width: grid.cellWidth
                    height: grid.cellHeight

                    Rectangle {
                        id: card
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 10
                        clip: true
                        color: itemMouse.containsMouse ? surfaceElevated : surfaceInput
                        border.width: 1
                        border.color: itemMouse.containsMouse ? recordRedHover : borderSubtle

                        Behavior on color { ColorAnimation { duration: 120 } }
                        Behavior on border.color { ColorAnimation { duration: 120 } }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6

                            Item {
                                Layout.fillWidth: true
                                Layout.preferredHeight: width
                                clip: true

                                Image {
                                    id: thumbImg
                                    anchors.fill: parent
                                    source: modelData.thumbUrl || modelData.fullUrl
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: true
                                }

                                Rectangle {
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 4
                                    radius: 3
                                    color: Qt.alpha(surfaceBase, 0.82)
                                    implicitWidth: resLabel.implicitWidth + 6
                                    implicitHeight: resLabel.implicitHeight + 2

                                    Label {
                                        id: resLabel
                                        anchors.centerIn: parent
                                        text: modelData.resolution || qsTr("HD")
                                        color: textPrimary
                                        font.family: monoFont
                                        font.pixelSize: 8
                                        font.weight: Font.Bold
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.margins: 4
                                    radius: 3
                                    color: Qt.alpha(surfaceBase, 0.82)
                                    implicitWidth: srcLabel.implicitWidth + 6
                                    implicitHeight: srcLabel.implicitHeight + 2

                                    Label {
                                        id: srcLabel
                                        anchors.centerIn: parent
                                        text: modelData.source || ""
                                        color: accentText
                                        font.family: monoFont
                                        font.pixelSize: 8
                                        font.weight: Font.Bold
                                    }
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: modelData.album || ""
                                color: textPrimary
                                font.family: displayFont
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                maximumLineCount: 1
                            }

                            Label {
                                Layout.fillWidth: true
                                text: (modelData.artist || "") + (modelData.year ? " (" + modelData.year + ")" : "")
                                color: textSecondary
                                font.family: bodyFont
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                maximumLineCount: 1
                            }

                            Item {
                                Layout.fillHeight: true
                            }
                        }

                        MouseArea {
                            id: itemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            enabled: !root.applyingCover
                            onClicked: {
                                root.applyingCover = true
                                root.errorText = ""
                                services.applyAlbumCover(
                                    root.targetAlbum || modelData.album,
                                    root.targetArtist || modelData.artist,
                                    modelData.fullUrl,
                                    root.targetFilePath
                                )
                            }
                        }
                    }
                }
            }

            Rectangle {
                anchors.fill: parent
                color: "#A0000000"
                visible: root.applyingCover

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 8

                    Label {
                        text: qsTr("Downloading & applying artwork…")
                        color: textPrimary
                        font.family: displayFont
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        Layout.alignment: Qt.AlignHCenter
                    }
                }
            }
        }
    }
}
