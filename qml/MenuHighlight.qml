import QtQuick

Rectangle {
    property bool highlighted: false

    radius: height / 2
    color: highlighted ? surfaceCardHover : "transparent"

    Behavior on color { ColorAnimation { duration: 90 } }
}
