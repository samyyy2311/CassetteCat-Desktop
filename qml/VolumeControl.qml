import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property real volume: 1.0
    property bool showPercentage: true
    signal volumeAdjusted(real newVolume)

    implicitWidth: 160
    implicitHeight: 30

    property color accentColor: window.recordRed
    property color accentHover: window.recordRedHover
    readonly property color recordRed: accentColor
    readonly property color recordRedHover: accentHover
    readonly property string monoFont: (typeof monoFontFamily !== "undefined" && monoFontFamily.length > 0) ? monoFontFamily : "IBM Plex Mono"

    readonly property int value: Math.round(root.volume * 100)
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
        const next = Math.max(0.0, Math.min(1.0, root.volume + step))
        if (next !== root.volume) root.volumeAdjusted(next)
    }

    property real lastNonZeroVolume: 0.8
    property bool isDragging: false

    function toggleMute() {
        if (root.volume > 0.001) {
            root.lastNonZeroVolume = root.volume
            root.volumeAdjusted(0.0)
        } else {
            root.volumeAdjusted(root.lastNonZeroVolume > 0.05 ? root.lastNonZeroVolume : 0.8)
        }
    }

    function iconForVolume(v) {
        if (v <= 0.001) return "volume-x"
        if (v < 0.5) return "volume-1"
        return "volume-2"
    }

    RowLayout {
        anchors.fill: parent
        spacing: 8

        Item {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24

            LucideIcon {
                anchors.centerIn: parent
                width: 16
                height: 16
                icon: root.iconForVolume(root.volume)
                color: iconMouse.containsMouse
                    ? root.recordRedHover
                    : (root.volume <= 0.001 ? root.recordRed : (volTrackMouse.containsMouse ? textPrimary : silverDim))
            }

            PressArea {
                id: iconMouse
                anchors.fill: parent
                name: root.volume <= 0.001 ? qsTr("Unmute") : qsTr("Mute")
                onClicked: root.toggleMute()
            }

            AppToolTip {
                targetItem: iconMouse
                text: root.volume <= 0.001 ? qsTr("Unmute") : qsTr("Mute")
                visibleTarget: iconMouse.containsMouse
            }
        }

        Item {
            id: sliderContainer
            Layout.fillWidth: true
            Layout.preferredHeight: 22

            Rectangle {
                id: trackGroove
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: (volTrackMouse.containsMouse || root.isDragging || root.activeFocus) ? 5 : 3
                radius: height / 2
                color: Qt.alpha(textPrimary, 0.16)
                border.width: 1
                border.color: Qt.alpha(textPrimary, 0.06)

                Behavior on height {
                    NumberAnimation { duration: 100; easing.type: Easing.OutQuad }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Math.round(trackGroove.width * Math.min(1.0, Math.max(0.0, root.volume)))
                    radius: height / 2
                    color: root.recordRed
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.max(0, Math.min(trackGroove.width - width, Math.round(trackGroove.width * Math.min(1.0, Math.max(0.0, root.volume))) - width / 2))
                    width: (volTrackMouse.containsMouse || root.isDragging || root.activeFocus) ? 10 : 7
                    height: (volTrackMouse.containsMouse || root.isDragging || root.activeFocus) ? 16 : 11
                    radius: 4
                    color: textStrong
                    border.width: 1.5
                    border.color: root.recordRed

                    Behavior on width {
                        NumberAnimation { duration: 80 }
                    }
                    Behavior on height {
                        NumberAnimation { duration: 80 }
                    }
                }
            }

            Rectangle {
                id: volTooltip
                visible: volTrackMouse.containsMouse && sliderContainer.width > 0
                y: -24
                x: Math.max(0, Math.min(sliderContainer.width - width, volTrackMouse.mouseX - width / 2))
                width: volTooltipText.implicitWidth + 10
                height: 18
                radius: 4
                color: surfaceCardHover
                border.width: 1
                border.color: root.recordRed

                Label {
                    id: volTooltipText
                    anchors.centerIn: parent
                    text: Math.round(Math.max(0.0, Math.min(1.0, volTrackMouse.mouseX / Math.max(1, sliderContainer.width))) * 100) + "%"
                    color: textPrimary
                    font.family: root.monoFont
                    font.pixelSize: 9
                    font.weight: Font.Bold
                }
            }

            MouseArea {
                id: volTrackMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor

                function applyVolume(mouseX) {
                    const fraction = Math.max(0.0, Math.min(1.0, mouseX / sliderContainer.width))
                    root.volumeAdjusted(fraction)
                }

                onPressed: mouse => {
                    root.isDragging = true
                    applyVolume(mouse.x)
                }

                onPositionChanged: mouse => {
                    if (root.isDragging) {
                        applyVolume(mouse.x)
                    }
                }

                onReleased: {
                    root.isDragging = false
                }

                onCanceled: {
                    root.isDragging = false
                }

                property real wheelTurn: 0
                onWheel: wheel => {
                    // A touchpad sends many small turns, which add up to whole percents; a phone's volume has no less.
                    wheelTurn += wheel.angleDelta.y
                    const percents = Math.trunc(wheelTurn / 24)
                    wheelTurn -= percents * 24
                    root.changeBy(percents / 100)
                }
            }
        }

        Label {
            id: pctLabel
            Layout.preferredWidth: root.showPercentage ? 34 : 0
            visible: root.showPercentage
            text: Math.round(root.volume * 100) + "%"
            color: (volTrackMouse.containsMouse || root.isDragging || pctMouse.containsMouse) ? textPrimary : silverDim
            font.family: root.monoFont
            font.pixelSize: 11
            font.weight: Font.Medium

            MouseArea {
                id: pctMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.toggleMute()
            }
        }
    }
}
