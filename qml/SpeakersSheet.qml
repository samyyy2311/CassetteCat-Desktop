import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: root

    property bool offlineBlackout: false
    readonly property var choices: [{ id: "", name: qsTr("This Computer"), kind: "" }].concat(speakers.speakers)

    maxWidth: 440
    onOpened: speakers.search()

    contentItem: ColumnLayout {
        spacing: 16

        DialogHeader {
            iconName: "speaker"
            title: qsTr("Play On")
            subtitle: root.offlineBlackout ? qsTr("Paused by Offline Blackout Mode")
                : speakers.activeName !== "" ? qsTr("Playing on %1").arg(speakers.activeName)
                : speakers.searching ? qsTr("Looking for speakers on this Wi-Fi")
                : qsTr("Playing on this computer")

            TransportButton {
                Layout.alignment: Qt.AlignTop
                Accessible.name: qsTr("Close")
                buttonSize: 32
                iconName: "x"
                tooltipText: qsTr("Close")
                onClicked: root.close()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: !root.offlineBlackout
            spacing: 6

            Repeater {
                model: root.choices

                ItemDelegate {
                    id: choice
                    required property var modelData
                    readonly property bool current: modelData.id === speakers.activeId
                    Layout.fillWidth: true
                    implicitHeight: 52
                    Accessible.name: modelData.kind ? qsTr("%1, %2").arg(modelData.name).arg(modelData.kind) : modelData.name
                    Accessible.checked: current
                    onClicked: {
                        speakers.choose(modelData.id)
                        root.close()
                    }

                    background: Rectangle {
                        radius: 10
                        color: choice.hovered ? surfaceCardHover : surfaceCard
                        border.width: choice.current || choice.visualFocus ? 2 : 1
                        border.color: choice.current || choice.visualFocus ? recordRed : borderSubtle
                    }

                    contentItem: RowLayout {
                        spacing: 12

                        LucideIcon {
                            Layout.leftMargin: 4
                            Layout.preferredWidth: 18
                            Layout.preferredHeight: 18
                            icon: choice.modelData.id === "" ? "laptop" : "speaker"
                            color: choice.current ? accentText : textSecondary
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Label {
                                Layout.fillWidth: true
                                text: choice.modelData.name
                                color: textPrimary
                                font.family: bodyFont
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }

                            Label {
                                visible: choice.modelData.kind !== ""
                                text: choice.modelData.kind
                                color: textSecondary
                                font.family: bodyFont
                                font.pixelSize: 12
                            }
                        }

                        LucideIcon {
                            visible: choice.current
                            Layout.rightMargin: 4
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 16
                            icon: "check"
                            color: accentText
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: root.offlineBlackout
                  ? qsTr("Turn off Offline Blackout Mode in Settings to play on speakers.")
                  : !speakers.searching && speakers.speakers.length === 0
                    ? qsTr("No speakers found on this Wi-Fi. Check that the speaker is on and on the same network.")
                    : qsTr("On a speaker, the equalizer, crossfade, ReplayGain and the visualizer are off. Windows may ask once to let CassetteCat use your network.")
            color: textSecondary
            font.family: bodyFont
            font.pixelSize: 13
            lineHeight: 1.3
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !root.offlineBlackout
            spacing: 10

            Item { Layout.fillWidth: true }

            SettingButton {
                text: speakers.searching ? qsTr("Searching") : qsTr("Search Again")
                iconName: "refresh-cw"
                enabled: !speakers.searching
                onClicked: speakers.search()
            }
        }
    }
}
