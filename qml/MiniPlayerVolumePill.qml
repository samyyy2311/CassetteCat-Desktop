import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    required property var playerController
    required property color surfacePill
    required property color borderCard
    required property color accentColor
    required property color silverDim
    signal closeRequested()

    function setVolume(val) {
        playerController.setVolume(Math.max(0.0, Math.min(1.0, val)))
    }

    readonly property int value: Math.round(playerController.volume * 100)
    readonly property int minimumValue: 0
    readonly property int maximumValue: 100
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: qsTr("Volume")
    Accessible.onIncreaseAction: root.changeBy(0.05)
    Accessible.onDecreaseAction: root.changeBy(-0.05)
    Keys.onShortcutOverride: event => event.accepted = event.modifiers === Qt.NoModifier
        && [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].includes(event.key)
    Keys.onLeftPressed: root.changeBy(-0.05)
    Keys.onDownPressed: root.changeBy(-0.05)
    Keys.onRightPressed: root.changeBy(0.05)
    Keys.onUpPressed: root.changeBy(0.05)

    function changeBy(step) {
        root.setVolume(playerController.volume + step)
    }

    width: 80
    height: 26
    radius: 13
    color: surfacePill
    border.width: root.activeFocus ? 2 : 1
    border.color: root.activeFocus ? accentColor : borderCard

    // Closes a moment after the pointer leaves, rather than on a click elsewhere: a window-wide catcher for that
    // click also sat above the slider, so the slider itself could never be used.
    HoverHandler { id: pillHover }
    Timer {
        interval: 1200
        running: root.visible && !pillHover.hovered && !trackMouse.pressed && !root.activeFocus && !muteButton.activeFocus
        onTriggered: root.closeRequested()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 4

        LucideIcon {
            Layout.preferredWidth: 12
            Layout.preferredHeight: 12
            icon: playerController.volume <= 0.001 ? "volume-x" : (playerController.volume < 0.5 ? "volume-1" : "volume-2")
            color: muteButton.containsMouse ? accentColor : silverDim

            PressArea {
                id: muteButton
                anchors.fill: parent
                name: playerController.volume > 0.001 ? qsTr("Mute") : qsTr("Unmute")
                onClicked: root.setVolume(playerController.volume > 0.001 ? 0.0 : 0.8)
            }
        }

        Item {
            id: trackItem
            Layout.fillWidth: true
            Layout.preferredHeight: 14

            Rectangle {
                id: groove
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 3
                radius: 1.5
                color: Qt.alpha(textStrong, 0.18)

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Math.round(groove.width * Math.min(1.0, Math.max(0.0, playerController.volume)))
                    radius: 1.5
                    color: accentColor
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.max(0, Math.min(groove.width - width, Math.round(groove.width * Math.min(1.0, Math.max(0.0, playerController.volume))) - width / 2))
                    width: 8
                    height: 8
                    radius: 4
                    color: textStrong
                }
            }

            MouseArea {
                id: trackMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                preventStealing: true
                onPressed: mouse => root.setVolume(mouse.x / trackItem.width)
                onPositionChanged: mouse => {
                    if (pressed)
                        root.setVolume(mouse.x / trackItem.width)
                }
            }
        }
    }
}
