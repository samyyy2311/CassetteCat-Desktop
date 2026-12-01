import QtQuick
import QtQuick.Controls

// A number as a cassette deck's tape counter: a window per digit on the app's raised button face, with the leading
// zeros dimmed.
Row {
    id: root
    property real value: 0
    property int padTo: 2
    property bool large: false
    // Lit in the accent once reached, as on a milestone's step.
    property bool lit: false
    // A counter heading a page counts up from zero each time this changes, and on to each new value after. Small ones
    // sit in lists and just show their value.
    property int entry: -1
    property real shown: 0
    readonly property real displayed: entry >= 0 ? shown : value
    // Shown as is, for the loading counter that winds on by itself.
    property string digitsOverride: ""

    readonly property string digits: {
        if (digitsOverride) return digitsOverride
        // Sized for the larger of where it's counting from and to, so the windows don't change as it counts down.
        const length = Math.max(padTo, String(Math.floor(Math.max(0, value, displayed))).length)
        return String(Math.floor(Math.max(0, displayed))).padStart(length, "0")
    }
    readonly property int firstSignificant: {
        const index = digits.search(/[1-9]/)
        return index < 0 ? digits.length - 1 : index
    }

    function countFrom(start) {
        counting.stop()
        counting.from = start
        counting.to = value
        counting.start()
    }

    onEntryChanged: if (entry >= 0) countFrom(0)
    onValueChanged: if (entry >= 0) countFrom(shown)
    Component.onCompleted: if (entry >= 0) countFrom(0)

    // Quick at first and settling slowly onto the value, as a counter does when the tape stops.
    NumberAnimation {
        id: counting
        target: root
        property: "shown"
        duration: 1200
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.16, 1, 0.3, 1, 1, 1]
    }

    spacing: 3
    Accessible.role: Accessible.StaticText
    Accessible.name: String(Math.floor(value))

    Repeater {
        model: root.digits.length

        Rectangle {
            required property int index
            width: root.large ? 34 : 18
            height: root.large ? 48 : 26
            radius: root.large ? 7 : 4
            border.width: 1
            border.color: capBorder
            gradient: Gradient {
                GradientStop { position: 0; color: capTop }
                GradientStop { position: 1; color: capBottom }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 1
                height: 1
                color: "#73000000"
            }

            Label {
                anchors.centerIn: parent
                text: root.digits[parent.index]
                color: parent.index < root.firstSignificant ? Qt.alpha(silverDim, 0.35)
                     : (root.lit ? accentText : textPrimary)
                font.family: monoFont
                font.pixelSize: root.large ? 28 : 15
                font.weight: Font.DemiBold
            }
        }
    }
}
