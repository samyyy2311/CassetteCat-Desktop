import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: root

    required property var remote
    property bool enabledSetting: true
    property bool offlineBlackout: false
    signal enableRequested(bool enabled)

    readonly property bool remoteOn: enabledSetting && !offlineBlackout
    // A phone playing its own music isn't controlling this computer.
    readonly property bool controlled: remote.controllerName !== "" && !remote.phonePlayback.isPlaying
    readonly property string phoneName: controlled ? remote.controllerName : remote.phonePlayback.name || remote.controllerName
    // With two phones, one controls while the other's music shows.
    readonly property string otherPhone: [remote.controllerName, remote.phonePlayback.name || ""]
        .find(name => name !== "" && name !== phoneName) || ""
    property bool showAddress: false

    maxWidth: 440
    onClosed: showAddress = false

    contentItem: ColumnLayout {
        spacing: 16

        DialogHeader {
            iconName: "smartphone"
            title: qsTr("Phone Remote")
            subtitle: root.offlineBlackout ? qsTr("Paused by Offline Blackout Mode")
                : !root.enabledSetting ? qsTr("Off")
                : root.controlled ? qsTr("Controlled from %1").arg(root.remote.controllerName)
                : root.phoneName !== "" ? (root.remote.phonePlayback.isPlaying ? qsTr("%1 is playing") : qsTr("%1 is paused")).arg(root.phoneName)
                : qsTr("Ready on %1").arg(root.remote.computerName)

            TransportButton {
                Layout.alignment: Qt.AlignTop
                Accessible.name: qsTr("Close")
                buttonSize: 32
                iconName: "x"
                tooltipText: qsTr("Close")
                onClicked: root.close()
            }
        }

        DialogText {
            visible: !root.remoteOn
            text: root.offlineBlackout
                  ? qsTr("Turn off Offline Blackout Mode in Settings to use your phone as a remote.")
                  : qsTr("Control this computer from the CassetteCat Android app, move music between them, and keep likes, playlists and backups in sync over your Wi-Fi.")
        }

        DialogText {
            visible: root.remoteOn && root.remote.codesUnread
            text: qsTr("New phones can't pair, phones can't be removed and the code can't be changed until the system's password store can be read")
        }

        DialogText {
            visible: root.remoteOn && root.phoneName === "" && !(root.remote.codesUnread && root.remote.address !== "")
            text: root.remote.address === ""
                  ? (root.remote.startFailed ? qsTr("Phone Remote couldn't start. Turn it off and on again in Settings, or restart CassetteCat.")
                                             : qsTr("Connect this computer to Wi-Fi to use your phone as a remote."))
                  : qsTr("On your phone, open CassetteCat on the same Wi-Fi, tap the devices button in Now Playing and choose %1. Then click Allow here.")
                    .arg(root.remote.computerName)
        }

        DialogText {
            visible: root.remoteOn && root.phoneName !== ""
            text: root.controlled
                  ? qsTr("Playback here follows your phone. Continue on the phone to move the music back to it.")
                  : (root.remote.phonePlayback.isPlaying
                     ? qsTr("%1 is playing on your phone. Play it here to move it to this computer.")
                     : qsTr("%1 is paused on your phone. Play it here to move it to this computer."))
                    .arg(root.remote.phonePlayback.title || qsTr("Music"))
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.remoteOn && root.remote.address !== "" && root.phoneName === "" && !root.remote.codesUnread
            spacing: 8

            Label {
                text: root.showAddress ? qsTr("Enter this in the app under Settings > Desktop Remote:") : qsTr("Phone can't find this computer?")
                color: root.showAddress ? textSecondary : accentText
                font.family: bodyFont
                font.pixelSize: 13

                PressArea {
                    anchors.fill: parent
                    visible: !root.showAddress
                    name: parent.text
                    onClicked: {
                        const keyboard = activeFocus
                        root.showAddress = true
                        if (keyboard) copyButton.forceActiveFocus()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.showAddress
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: root.remote.address + "#" + root.remote.codeWithCheck
                    color: textPrimary
                    font.family: monoFont
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }

                SettingButton {
                    id: copyButton
                    text: qsTr("Copy")
                    onClicked: appSettings.copyToClipboard(root.remote.address + "#" + root.remote.codeWithCheck)
                }

                SettingButton {
                    iconName: "refresh-cw"
                    accessibleName: qsTr("New pairing code. Paired phones will need to pair again.")
                    enabled: !root.remote.codesUnread
                    onClicked: newCodeConfirm.open()
                }
            }
        }

        ConfirmPopup {
            id: newCodeConfirm
            iconName: "key-round"
            title: qsTr("New Pairing Code?")
            subtitle: qsTr("Phones paired by address will need it")
            message: qsTr("Phones that paired by entering the address lose access until you give them the new code. Phones under Paired Phones stay connected.")
            confirmText: qsTr("New Code")
            onConfirmed: root.remote.regenerateCode()
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.remoteOn && root.otherPhone !== ""
            spacing: 10

            DialogText {
                Layout.fillWidth: true
                text: qsTr("%1 is also connected.").arg(root.otherPhone)
            }

            SettingButton {
                text: qsTr("Disconnect")
                accessibleName: qsTr("Disconnect %1").arg(root.otherPhone)
                onClicked: {
                    root.remote.disconnectPhone(root.otherPhone)
                    root.close()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            Item { Layout.fillWidth: true }

            SettingButton {
                visible: root.remoteOn && root.phoneName !== ""
                text: qsTr("Disconnect")
                accessibleName: qsTr("Disconnect %1").arg(root.phoneName)
                onClicked: {
                    root.remote.disconnectPhone(root.phoneName)
                    root.close()
                }
            }

            SettingButton {
                visible: root.remoteOn && root.controlled
                text: qsTr("Continue on %1").arg(root.phoneName)
                primary: true
                onClicked: {
                    root.remote.continueOnPhone()
                    root.close()
                }
            }

            SettingButton {
                visible: root.remoteOn && !root.controlled && !!root.remote.phonePlayback.title
                text: qsTr("Play Here")
                primary: true
                onClicked: {
                    root.remote.sendToPhone("handoff")
                    root.close()
                }
            }

            SettingButton {
                visible: !root.enabledSetting && !root.offlineBlackout
                text: qsTr("Turn On")
                primary: true
                onClicked: root.enableRequested(true)
            }
        }
    }
}
