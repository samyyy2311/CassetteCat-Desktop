import QtQuick
import QtQuick.Layouts

// While the record is worked out: the tape counter winding on and a row of meters rising and falling.
ColumnLayout {
    id: root
    property real wound: 0
    property real phase: 0
    readonly property int segments: 12

    spacing: 0
    Accessible.role: Accessible.ProgressBar
    Accessible.name: qsTr("Winding through your record")

    // Winding on like an odometer: the last digit turns fastest and each one before it ten times slower.
    NumberAnimation on wound {
        running: root.visible
        from: 0
        to: 100000
        duration: 100000 * 1000 / 18
        loops: Animation.Infinite
    }

    NumberAnimation on phase {
        running: root.visible
        from: 0
        to: 2 * Math.PI
        duration: 2400
        loops: Animation.Infinite
    }

    OverlineLabel {
        text: qsTr("Winding through your record")
    }

    TapeCounter {
        Layout.topMargin: 14
        large: true
        digitsOverride: String(Math.floor(root.wound)).padStart(5, "0")
    }

    Row {
        id: meters
        Layout.topMargin: 36
        Layout.fillWidth: true
        Layout.preferredHeight: 120
        spacing: 6

        Repeater {
            model: 12

            Column {
                id: meter
                required property int index
                // Two waves at different speeds, so the meters don't move in lockstep.
                readonly property int litSegments: Math.floor(root.segments * (0.48 + 0.3 * Math.sin(root.phase + index * 0.55)
                                                                               + 0.12 * Math.sin(2 * root.phase - index * 0.9)))
                width: (meters.width - meters.spacing * 11) / 12
                height: meters.height
                spacing: 3

                Repeater {
                    model: root.segments

                    Rectangle {
                        required property int index
                        readonly property bool on: root.segments - index <= meter.litSegments
                        width: meter.width
                        height: (meter.height - meter.spacing * (root.segments - 1)) / root.segments
                        radius: 2
                        color: !on ? Qt.alpha(surfaceElevated, 0.5)
                             : index === root.segments - meter.litSegments && meter.litSegments > root.segments * 0.8 ? accentText
                             : Qt.alpha(silverDim, 0.5)
                    }
                }
            }
        }
    }
}
