import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: root

    required property var appWindow
    property int step: 0
    readonly property var steps: [
        { icon: "", title: qsTr("Welcome to CassetteCat") },
        { icon: "folder", title: qsTr("Where's Your Music?") },
        { icon: "folder-input", title: qsTr("Bring Your History") },
        { icon: "pencil", title: qsTr("Make It Yours") },
        { icon: "smartphone", title: qsTr("Use Your Phone as a Remote") }
    ]
    readonly property bool serverConnected: streaming.subsonicConnected || streaming.jellyfinConnected
    property string serverProtocol: ""
    // Each step scrolls within the window, so its buttons stay in view.
    readonly property int stepHeight: (root.parent ? root.parent.height : 700) - 260

    // Signing in swaps the tall form for one row, which would leave the step scrolled past its end.
    onServerConnectedChanged: musicScroll.contentY = 0

    signal addFolderRequested()
    signal restoreBackupRequested()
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
            text: qsTr("A player for the music you own. It plays files on this computer and from your own Subsonic or Jellyfin server, and pairs with the CassetteCat Android app over your Wi-Fi.")
        }

        AppFlickable {
            id: musicScroll
            visible: root.step === 1
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(musicStep.implicitHeight, root.stepHeight)
            contentWidth: width
            contentHeight: musicStep.implicitHeight
            clip: true
            ScrollBar.vertical: AutoHideScrollBar {}

            ColumnLayout {
                id: musicStep
                width: parent.width
                spacing: 16

                Body {
                    text: qsTr("Play music from folders on this computer, from a server, or both. You can change this later in Settings.")
                }

                SectionLabel { text: qsTr("On This Computer") }

                SettingCard {

                    SettingRow {
                        iconName: "folder"
                        title: qsTr("Music Folders")
                        subtitle: library.folders.length > 0
                                  ? (qsTr("%n folder(s)", "", library.folders.length) + "  •  " + qsTr("%n song(s)", "", library.trackCount))
                                  : qsTr("No Folders Yet")

                        SettingButton {
                            text: qsTr("Add Folder")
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

                SectionLabel { text: qsTr("On a Server") }

                SettingCard {
                    visible: root.serverConnected

                    SettingRow {
                        iconName: "server"
                        title: streaming.subsonicConnected ? "Subsonic" : "Jellyfin"
                        subtitle: qsTr("Connected")
                    }
                }

                SettingCard {
                    visible: !root.serverConnected && root.serverProtocol === ""

                    SettingRow {
                        iconName: "server"
                        title: "Subsonic"
                        subtitle: qsTr("Navidrome, gonic or another Subsonic server")

                        SettingButton {
                            text: qsTr("Sign In")
                            onClicked: root.serverProtocol = "subsonic"
                        }
                    }

                    SettingDivider {}

                    SettingRow {
                        iconName: "server"
                        title: "Jellyfin"
                        subtitle: qsTr("Your Jellyfin server's music")

                        SettingButton {
                            text: qsTr("Sign In")
                            onClicked: root.serverProtocol = "jellyfin"
                        }
                    }
                }

                Loader {
                    Layout.fillWidth: true
                    visible: active
                    active: !root.serverConnected && root.serverProtocol !== ""
                    sourceComponent: ServerConnectForm {
                        appWindow: root.appWindow
                        streamingController: streaming
                        protocol: root.serverProtocol
                        serviceLabel: root.serverProtocol === "jellyfin" ? "JELLYFIN" : "SUBSONIC"
                        serviceColor: root.serverProtocol === "jellyfin" ? jellyfinColor : subsonicColor
                        description: root.serverProtocol === "jellyfin" ? qsTr("Stream music from your Jellyfin server")
                                                                        : qsTr("Connect to Navidrome, gonic, or another Subsonic server")
                        urlPlaceholder: root.serverProtocol === "jellyfin" ? qsTr("Server URL (for example, 192.168.1.112:8096)")
                                                                           : qsTr("Server URL (for example, 192.168.1.112:4533)")
                    }
                }
            }
        }

        Body {
            visible: root.step === 2
            text: qsTr("Bring in what you've played and set up before. Both are optional, and both are also in Settings.")
        }

        SettingCard {
            visible: root.step === 2

            SettingRow {
                iconName: "folder-input"
                title: qsTr("Import Listening History")
                subtitle: qsTr("Plays from Spotify, Apple Music, YouTube Music or ListenBrainz")

                SettingButton {
                    text: qsTr("Import")
                    onClicked: historyImport.open()
                }
            }

            SettingDivider {}

            SettingRow {
                iconName: "save"
                title: qsTr("Restore a CassetteCat Backup")
                subtitle: qsTr("Settings, favorites, saved queues and filters from another computer")

                SettingButton {
                    text: qsTr("Choose File")
                    onClicked: root.restoreBackupRequested()
                }
            }
        }

        AppFlickable {
            visible: root.step === 3
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(appearance.implicitHeight, root.stepHeight)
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
                nowPlayingVisualizer: root.appWindow.nowPlayingVisualizer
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
                onNowPlayingVisualizerSelected: value => root.appWindow.nowPlayingVisualizer = value
                onSeekBarStyleSelected: value => root.appWindow.seekBarStyle = value
                onFloatingPlayerBarSelected: value => root.appWindow.floatingPlayerBar = value
                onPlayerBarGlassSelected: value => root.appWindow.playerBarGlass = value
                onPlayerBarBlurSelected: value => root.appWindow.playerBarBlur = value
                onAppThemeSelected: value => root.appWindow.appTheme = value
                onShowRemainingTimeSelected: value => root.appWindow.showRemainingTime = value
            }
        }

        Body {
            visible: root.step === 4
            text: qsTr("Control this computer from the CassetteCat Android app, move music between them, and keep likes, playlists and backups in sync over your Wi-Fi.")
        }

        SettingCard {
            visible: root.step === 4

            SettingRow {
                iconName: "smartphone"
                title: qsTr("Phone Remote")
                subtitle: root.appWindow.offlineBlackout ? qsTr("Paused by Offline Blackout Mode")
                    : !root.appWindow.svcPhoneRemote ? qsTr("Off")
                    : phoneRemote.address === "" ? qsTr("Connect this computer to Wi-Fi to use your phone as a remote.")
                    : qsTr("On your phone, open CassetteCat on the same Wi-Fi, tap the devices button in Now Playing and choose %1. Then click Allow here.").arg(phoneRemote.computerName)

                SettingSwitch {
                    checked: root.appWindow.svcPhoneRemote
                    Accessible.name: qsTr("Phone Remote")
                    onToggled: val => root.appWindow.svcPhoneRemote = val
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            SettingButton {
                text: root.step === 0 ? qsTr("Skip Setup") : qsTr("Back")
                // On the server form, Back returns to the choice of server first.
                onClicked: root.step === 0 ? root.close()
                    : root.step === 1 && root.serverProtocol !== "" && !root.serverConnected ? root.serverProtocol = ""
                    : root.step--
            }

            Item { Layout.fillWidth: true }

            SettingButton {
                text: root.step === 0 ? qsTr("Get started")
                    : root.step === root.steps.length - 1 ? qsTr("Start listening")
                    : root.step === 1 && library.folders.length === 0 && !root.serverConnected ? qsTr("Skip for now")
                    : qsTr("Continue")
                primary: true
                onClicked: root.step === root.steps.length - 1 ? root.close() : root.step++
            }
        }
    }

    ListeningHistoryImport {
        id: historyImport
    }
}
