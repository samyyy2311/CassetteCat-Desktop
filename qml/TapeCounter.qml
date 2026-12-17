import QtQuick
import QtQuick.Controls

Rectangle {
    id: root
    property real value: 0
    property int padTo: 2
    property bool large: false
    // Lit in the accent once reached.
    property bool lit: false
    // Counts up when this changes; small ones in lists just show their value.
    property int entry: -1
    property real shown: 0
    readonly property real displayed: entry >= 0 ? shown : value
    // For the loading counter that winds by itself.
    property string digitsOverride: ""

    readonly property string digits: {
        if (digitsOverride) return digitsOverride
        // Sized for the larger end, so windows don't change while counting.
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

    // Settles slowly, like a tape counter stopping.
    NumberAnimation {
        id: counting
        target: root
        property: "shown"
        duration: 1200
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.16, 1, 0.3, 1, 1, 1]
    }

    implicitWidth: digitRow.implicitWidth
    implicitHeight: large ? 48 : 26
    radius: large ? 7 : 4
    border.width: 1
    border.color: capBorder
    gradient: Gradient {
        GradientStop { position: 0; color: capTop }
        GradientStop { position: 1; color: capBottom }
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: String(Math.floor(value))

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 1
        height: 1
        color: Qt.alpha(capBottom, 0.45)
    }

    Row {
        id: digitRow
        height: parent.height

        Repeater {
            model: root.digits.length

            Row {
                id: wheel
                required property int index
                height: digitRow.height

                Rectangle {
                    visible: wheel.index > 0
                    width: 1
                    height: parent.height
                    color: Qt.alpha(capBorder, 0.5)
                }

                Item {
                    width: root.large ? 32 : 16
                    height: parent.height

                    Label {
                        anchors.centerIn: parent
                        text: root.digits[wheel.index]
                        color: wheel.index < root.firstSignificant ? Qt.alpha(silverDim, 0.35)
                             : (root.lit ? accentText : textPrimary)
                        font.family: monoFont
                        font.pixelSize: root.large ? 28 : 15
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }
}
