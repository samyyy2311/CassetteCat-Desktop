import QtQuick

Rectangle {
    id: root
    property bool highlighted: false
    property bool current: false

    color: surfaceCard
    clip: true
    scale: highlighted ? 1.03 : 1.0

    Behavior on scale { NumberAnimation { duration: UiConstants.durationStd; easing.type: UiConstants.easingStd } }

    // Above the artwork, which would hide a border on the frame.
    Rectangle {
        anchors.fill: parent
        z: 1
        radius: root.radius
        color: "transparent"
        border.width: root.highlighted || root.current ? 1.5 : 1
        border.color: root.highlighted || root.current ? recordRed : Qt.alpha(textStrong, 0.08)

        Behavior on border.color { ColorAnimation { duration: UiConstants.durationFast } }
    }
}
