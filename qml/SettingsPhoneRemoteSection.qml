import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property bool offlineBlackout: false
    property bool svcPhoneRemote: false
    property bool matchPhoneLook: false
    property bool codeShown: false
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
                 : root.phoneName !== "" ? (phoneRemote.phonePlayback.isPlaying ? qsTr("%1 is playing") : qsTr("%1 is paused")).arg(root.phoneName)
                 : phoneRemote.startFailed ? qsTr("Phone Remote Couldn't Start")
                 : phoneRemote.address !== "" ? qsTr("Pair a Phone") : qsTr("No Network Connection")
            subtitle: root.phoneName !== "" ? qsTr("Connected over Wi-Fi to %1").arg(phoneRemote.computerName)
                    : phoneRemote.address !== ""
                      ? qsTr("In the app, tap the devices button in Now Playing and choose %1, then allow it here").arg(phoneRemote.computerName)
                      : phoneRemote.startFailed ? qsTr("Turn it off and on again. If that doesn't help, restart CassetteCat")
                      : qsTr("Connect this computer to Wi-Fi to pair a phone")
        }

        SettingDivider { visible: root.remoteOn && phoneRemote.pairingPaused }

        SettingRow {
            visible: root.remoteOn && phoneRemote.pairingPaused
            iconName: "shield"
            title: qsTr("Pairing Paused")
            subtitle: qsTr("Several pairing attempts stopped before showing a number, which can mean someone is interfering. New phones can ask again in 10 minutes, or when you resume. Paired phones keep working")

            SettingButton {
                text: qsTr("Resume")
                accessibleName: qsTr("Resume pairing")
                onClicked: phoneRemote.resumePairing()
            }
        }

        SettingDivider { visible: root.remoteOn && !phoneRemote.pairingNumberSeen }

        SettingRow {
            visible: root.remoteOn && !phoneRemote.pairingNumberSeen
            iconName: "smartphone"
            title: qsTr("Allow Older Phone Apps")
            subtitle: qsTr("Older versions can't show a number to compare, so you can't be sure which phone is asking. It's safer to update the app, or type the code below into it. Not available once a phone with a number is paired")

            SettingSwitch {
                Accessible.name: qsTr("Allow Older Phone Apps")
                checked: phoneRemote.allowsUnnumbered
                onToggled: val => phoneRemote.allowsUnnumbered = val
            }
        }

        SettingDivider { visible: root.remoteOn }

        SettingRow {
            visible: root.remoteOn
            iconName: "palette"
            title: qsTr("Match Phone's Look")
            subtitle: qsTr("Theme and accent follow the paired phone, and the phone follows this computer, when it has the same setting on")

            SettingSwitch {
                Accessible.name: qsTr("Match Phone's Look")
                checked: root.matchPhoneLook
                onToggled: val => root.matchPhoneLookSelected(val)
            }
        }

        SettingDivider { visible: root.remoteOn }

        SettingRow {
            visible: root.remoteOn
            iconName: "list-music"
            title: qsTr("Party Mode")
            subtitle: qsTr("Guests with the CassetteCat app on this Wi-Fi can ask to join. Once you allow them, each can add up to 3 songs at a time to Up Next")

            SettingSwitch {
                Accessible.name: qsTr("Party Mode")
                checked: phoneRemote.partyMode
                onToggled: val => phoneRemote.partyMode = val
            }
        }
    }

    SectionLabel {
        visible: root.remoteOn && phoneRemote.partyMode
        text: qsTr("Party Guests")
    }

    SettingCard {
        visible: root.remoteOn && phoneRemote.partyMode

        SettingRow {
            visible: phoneRemote.partyGuests.length === 0
            iconName: "smartphone"
            title: qsTr("No Guests Yet")
            subtitle: qsTr("In the app, guests choose Join a Party and pick %1, then you allow each one here").arg(phoneRemote.computerName)
        }

        Repeater {
            model: phoneRemote.partyGuests

            ColumnLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                spacing: 0

                SettingDivider { visible: index > 0 }

                SettingRow {
                    iconName: "smartphone"
                    title: modelData.name
                    subtitle: qsTr("Can add songs. Their songs stay in Up Next if you remove them")

                    SettingButton {
                        text: qsTr("Remove")
                        accessibleName: qsTr("Remove %1 from the party").arg(modelData.name)
                        onClicked: phoneRemote.removeGuest(modelData.name)
                    }
                }
            }
        }
    }

    SectionLabel {
        visible: root.remoteOn
        text: qsTr("Paired Phones")
    }

    SettingCard {
        visible: root.remoteOn

        // Nothing could be saved, so a removed phone would work again after a restart.
        SettingRow {
            visible: phoneRemote.codesUnread
            iconName: "key-round"
            title: qsTr("Password Store Unavailable")
            subtitle: qsTr("New phones can't pair, phones can't be removed and the code can't be changed until the system's password store can be read")
        }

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
                        enabled: !phoneRemote.codesUnread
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

            Value { text: phoneRemote.address + "#" + (root.codeShown ? phoneRemote.codeWithCheck : "••••••") }

            SettingButton {
                text: copiedTimer.running ? qsTr("Copied") : qsTr("Copy")
                iconName: copiedTimer.running ? "check" : ""
                onClicked: {
                    appSettings.copyToClipboard(phoneRemote.address + "#" + phoneRemote.codeWithCheck)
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

            Value { text: root.codeShown ? phoneRemote.codeWithCheck : "••••••" }

            SettingButton {
                text: root.codeShown ? qsTr("Hide") : qsTr("Show")
                accessibleName: root.codeShown ? qsTr("Hide pairing code") : qsTr("Show pairing code")
                onClicked: root.codeShown = !root.codeShown
            }

            SettingButton {
                text: qsTr("New Code")
                iconName: "refresh-cw"
                enabled: !phoneRemote.codesUnread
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
