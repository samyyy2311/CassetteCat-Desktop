import QtQuick

// A level meter in segments, lit up to its progress, like a deck's.
Row {
    id: root
    property real progress: 0
    property color litColor: textPrimary
    property int segments: 16

    spacing: 2

    Repeater {
        model: root.segments

        Rectangle {
            required property int index
            width: 10
            height: 6
            radius: 1
            color: index < Math.round(root.progress * root.segments) ? root.litColor : borderSubtle
        }
    }
}
