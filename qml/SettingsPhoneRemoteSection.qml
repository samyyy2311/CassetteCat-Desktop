import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property bool offlineBlackout: false
    property bool svcPhoneRemote: false
    property bool matchPhoneLook: false
    readonly property bool remoteOn: svcPhoneRemote && !offlineBlackout
    readonly property string phoneName: phoneRemote.controllerName || (phoneRemote.phonePlayback.name || "")

    signal serviceToggleRequested(string name, bool value)
    signal matchPhoneLookSelected(bool value)

    spacing: 0

    component Value: Label {
        color: textPrimary
        font.family: monoFont
        font.pixelSize: 13
    }

    SectionLabel { text: qsTr("Phone Remote") }

    SettingCard {
        SettingRow {
            iconName: "smartphone"
            title: root.offlineBlackout ? qsTr("Control From Your Phone (paused)") : qsTr("Control From Your Phone")
            subtitle: root.offlineBlackout
                      ? qsTr("Turn off Offline Blackout Mode to use your phone as a remote")
                      : qsTr("The CassetteCat Android app on the same Wi-Fi can control playback, move music between devices and sync likes, playlists and backups")

            SettingSwitch {
                enabled: !root.offlineBlackout
                checked: root.remoteOn
                onToggled: val => root.serviceToggleRequested("phoneRemote", val)
            }
        }

        SettingDivider { visible: root.remoteOn }

        SettingRow {
            visible: root.remoteOn
            iconName: "link"
            title: phoneRemote.controllerName !== "" ? qsTr("Controlled from %1").arg(phoneRemote.controllerName)
                 : root.phoneName !== "" ? qsTr("%1 is playing").arg(root.phoneName)
                 : phoneRemote.address !== "" ? qsTr("Pair a Phone") : qsTr("No Network Connection")
            subtitle: root.phoneName !== "" ? qsTr("Connected over Wi-Fi to %1").arg(phoneRemote.computerName)
                    : phoneRemote.address !== ""
                      ? qsTr("In the app, tap the devices button in Now Playing and choose %1, then allow it here").arg(phoneRemote.computerName)
                      : qsTr("Connect this computer to Wi-Fi to pair a phone")
        }

        SettingDivider { visible: root.remoteOn }

        SettingRow {
            visible: root.remoteOn
            iconName: "palette"
            title: qsTr("Match Phone's Look")
            subtitle: qsTr("Theme and accent follow the paired phone, and the phone follows this computer, when it has the same setting on")

            SettingSwitch {
                checked: root.matchPhoneLook
                onToggled: val => root.matchPhoneLookSelected(val)
            }
        }
    }

    SectionLabel {
        visible: root.remoteOn
        text: qsTr("Paired Phones")
    }

    SettingCard {
        visible: root.remoteOn

        SettingRow {
            visible: phoneRemote.pairedPhones.length === 0
            iconName: "smartphone"
            title: qsTr("No Phones Yet")
            subtitle: qsTr("Phones you allow from this computer appear here")
        }

        Repeater {
            model: phoneRemote.pairedPhones

            ColumnLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                spacing: 0

                SettingDivider { visible: index > 0 }

                SettingRow {
                    iconName: "smartphone"
                    title: modelData.name
                    subtitle: modelData.name === root.phoneName ? qsTr("Connected now") : qsTr("Paired")

                    SettingButton {
                        text: qsTr("Remove")
                        accessibleName: qsTr("Remove %1").arg(modelData.name)
                        onClicked: phoneRemote.unpairPhone(modelData.code)
                    }
                }
            }
        }
    }

    SectionLabel {
        visible: root.remoteOn && phoneRemote.address !== ""
        text: qsTr("Pair Manually")
    }

    SettingCard {
        visible: root.remoteOn && phoneRemote.address !== ""

        SettingRow {
            iconName: "globe"
            title: qsTr("Address")
            subtitle: qsTr("If your phone can't find this computer, enter this in the app under Settings, Desktop Remote")

            Value { text: phoneRemote.address + "#" + phoneRemote.code }

            SettingButton {
                text: copiedTimer.running ? qsTr("Copied") : qsTr("Copy")
                iconName: copiedTimer.running ? "check" : ""
                onClicked: {
                    appSettings.copyToClipboard(phoneRemote.address + "#" + phoneRemote.code)
                    copiedTimer.restart()
                }

                Timer {
                    id: copiedTimer
                    interval: 2000
                }
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "key-round"
            title: qsTr("Pairing Code")
            subtitle: qsTr("For pairing by address. A new code unpairs phones paired that way; phones listed above stay paired")

            Value { text: phoneRemote.code }

            SettingButton {
                text: qsTr("New Code")
                iconName: "refresh-cw"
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
        onConfirmed: phoneRemote.regenerateCode()
    }
}
