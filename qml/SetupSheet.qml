import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: root

    required property var appWindow
    property int step: 0
    readonly property var steps: [
        { icon: "", title: qsTr("Welcome to CassetteCat") },
        { icon: "folder", title: qsTr("Choose your music") },
        { icon: "pencil", title: qsTr("Make it yours") }
    ]

    signal addFolderRequested()
    signal finished()

    maxWidth: 560
    closePolicy: Popup.CloseOnEscape
    onClosed: root.finished()

    component Body: Label {
        Layout.fillWidth: true
        color: textSecondary
        font.family: bodyFont
        font.pixelSize: 13
        lineHeight: 1.3
        wrapMode: Text.WordWrap
    }

    contentItem: ColumnLayout {
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Image {
                visible: root.step === 0
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                source: "qrc:/qt/qml/CassetteCat/assets/cassettecat_icon.png"
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }

            Rectangle {
                visible: root.step > 0
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                radius: 18
                color: "transparent"
                border.width: 1
                border.color: recordRed

                LucideIcon {
                    anchors.centerIn: parent
                    width: 18
                    height: 18
                    icon: root.steps[root.step].icon
                    color: recordRed
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    text: root.steps[root.step].title
                    color: textPrimary
                    font.family: displayFont
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Label {
                    text: qsTr("Step %1 of %2").arg(root.step + 1).arg(root.steps.length)
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 12
                }
            }
        }

        Body {
            visible: root.step === 0
            text: qsTr("A player for the music you own. It plays files from folders on this computer, works without an internet connection, and pairs with the CassetteCat Android app over your Wi-Fi.")
        }

        Body {
            visible: root.step === 1
            text: qsTr("CassetteCat builds your library from the folders you choose, and picks up new files as you add them. You can change these later in Settings > Library.")
        }

        SettingCard {
            visible: root.step === 1

            SettingRow {
                iconName: "folder"
                title: qsTr("Music Folders")
                subtitle: library.folders.length > 0
                          ? (qsTr("%n folder(s)", "", library.folders.length) + "  •  " + qsTr("%n song(s)", "", library.trackCount))
                          : qsTr("No folders yet")

                SettingButton {
                    text: qsTr("Add folder")
                    onClicked: root.addFolderRequested()
                }
            }

            // Scrolls past four folders so the step's buttons stay in the window.
            AppFlickable {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(folderList.implicitHeight, 184)
                contentWidth: width
                contentHeight: folderList.implicitHeight
                clip: true
                ScrollBar.vertical: AutoHideScrollBar {}

                SettingsPathList {
                    id: folderList
                    width: parent.width
                    paths: library.folders
                    onRemoveRequested: path => library.removeFolder(path)
                }
            }
        }

        AppFlickable {
            visible: root.step === 2
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(appearance.implicitHeight,
                                             (root.parent ? root.parent.height : 700) - 260)
            contentWidth: width
            contentHeight: appearance.implicitHeight
            clip: true
            ScrollBar.vertical: AutoHideScrollBar {}

            SettingsAppearanceSection {
                id: appearance
                width: parent.width
                accentName: root.appWindow.accentName
                customAccentColor: root.appWindow.customAccentColor
                albumArtRadius: root.appWindow.albumArtRadius
                nowPlayingBackdrop: root.appWindow.nowPlayingBackdrop
                seekBarStyle: root.appWindow.seekBarStyle
                floatingPlayerBar: root.appWindow.floatingPlayerBar
                playerBarGlass: root.appWindow.playerBarGlass
                playerBarBlur: root.appWindow.playerBarBlur
                appTheme: root.appWindow.appTheme
                showRemainingTime: root.appWindow.showRemainingTime
                appFont: root.appWindow.appFont
                fontFamilies: root.appWindow.fontFamilies
                onAppFontSelected: value => root.appWindow.appFont = value
                onAccentSelected: value => root.appWindow.accentName = value
                onCustomAccentSelected: hex => {
                    root.appWindow.customAccentColor = hex
                    root.appWindow.accentName = "custom"
                }
                onAlbumArtRadiusSelected: value => root.appWindow.albumArtRadius = value
                onNowPlayingBackdropSelected: value => root.appWindow.nowPlayingBackdrop = value
                onSeekBarStyleSelected: value => root.appWindow.seekBarStyle = value
                onFloatingPlayerBarSelected: value => root.appWindow.floatingPlayerBar = value
                onPlayerBarGlassSelected: value => root.appWindow.playerBarGlass = value
                onPlayerBarBlurSelected: value => root.appWindow.playerBarBlur = value
                onAppThemeSelected: value => root.appWindow.appTheme = value
                onShowRemainingTimeSelected: value => root.appWindow.showRemainingTime = value
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            SettingButton {
                text: root.step === 0 ? qsTr("Skip setup") : qsTr("Back")
                onClicked: root.step === 0 ? root.close() : root.step--
            }

            Item { Layout.fillWidth: true }

            SettingButton {
                text: root.step === 0 ? qsTr("Get started")
                    : root.step === root.steps.length - 1 ? qsTr("Start listening")
                    : library.folders.length > 0 ? qsTr("Continue") : qsTr("Skip for now")
                primary: true
                onClicked: root.step === root.steps.length - 1 ? root.close() : root.step++
            }
        }
    }
}
