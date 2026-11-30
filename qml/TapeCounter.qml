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

    readonly property string digits: {
        const whole = String(Math.max(0, Math.floor(value)))
        return whole.padStart(Math.max(padTo, whole.length), "0")
    }
    readonly property int firstSignificant: {
        const index = digits.search(/[1-9]/)
        return index < 0 ? digits.length - 1 : index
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
