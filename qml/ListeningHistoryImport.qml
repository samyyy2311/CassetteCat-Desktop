import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// Brings in plays made elsewhere: says where each service keeps its history download, then reads the files chosen.
AppDialog {
    id: root

    maxWidth: 480
    // A short window keeps the buttons in view, with the rest scrolling above them.
    height: Math.min(implicitHeight, (parent ? parent.height : 600) - 32)

    contentItem: ColumnLayout {
        spacing: 16

        DialogHeader {
            iconName: "folder-input"
            title: qsTr("Import listening history")
            subtitle: qsTr("Bring in the plays you made elsewhere")
        }

        AppFlickable {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: body.implicitHeight
            contentWidth: width
            contentHeight: body.implicitHeight
            clip: true
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: AutoHideScrollBar {}

            ColumnLayout {
                id: body
                width: scroll.width
                spacing: 16

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Ask your music service for a copy of your data, then choose the zip or files it sends.")
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: sources.implicitHeight
                    radius: 12
                    color: surfaceElevated

                    ColumnLayout {
                        id: sources
                        anchors.left: parent.left
                        anchors.right: parent.right
                        spacing: 0

                        Repeater {
                            model: [
                                { name: "Spotify", where: qsTr("Account, Privacy settings, Extended streaming history") },
                                { name: "Apple Music", where: qsTr("privacy.apple.com, Get a copy of your data, Apple Media Services") },
                                { name: "YouTube Music", where: qsTr("Google Takeout, YouTube and YouTube Music, history") },
                                { name: "ListenBrainz", where: qsTr("Settings, Export, including a history brought in from Last.fm") }
                            ]

                            ColumnLayout {
                                id: source
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                spacing: 0

                                SettingDivider {
                                    visible: source.index > 0
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.margins: 14
                                    spacing: 12

                                    Label {
                                        Layout.alignment: Qt.AlignTop
                                        Layout.preferredWidth: 14
                                        text: source.index + 1
                                        color: accentText
                                        font.family: monoFont
                                        font.pixelSize: 13
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Label {
                                            text: source.modelData.name
                                            color: textPrimary
                                            font.family: displayFont
                                            font.pixelSize: 14
                                            font.weight: Font.DemiBold
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: source.modelData.where
                                            color: textSecondary
                                            font.family: bodyFont
                                            font.pixelSize: 12
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    LucideIcon {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16
                        icon: "shield"
                        color: textSecondary
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Read on this computer and never sent to any service; the plays imported reach your phone when it syncs. Plays already in your record are skipped, so importing again is safe.")
                        color: textSecondary
                        font.family: bodyFont
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            Item { Layout.fillWidth: true }

            SettingButton {
                text: qsTr("Cancel")
                onClicked: root.close()
            }

            SettingButton {
                text: qsTr("Choose files")
                iconName: "folder"
                primary: true
                enabled: !library.importingHistory
                onClicked: filesDialog.open()
            }
        }
    }

    FileDialog {
        id: filesDialog
        title: qsTr("Choose listening history")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Listening history (*.zip *.json *.jsonl *.csv)"), qsTr("All files (*)")]
        onAccepted: {
            root.close()
            library.importListeningHistory(selectedFiles.map(url => library.localPath(url)))
        }
    }
}
