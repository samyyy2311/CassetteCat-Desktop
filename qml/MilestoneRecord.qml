import QtQuick
import "Milestones.js" as Milestones

// A milestone as a record: grooves, a rim in its tier's colour, and a label in that colour or, for an artist, their
// photo. Faint until it's reached.
Item {
    id: root
    property real threshold: 100
    property string artist: ""
    property bool reached: true
    readonly property color tierColor: Milestones.tier(threshold).color
    readonly property bool loading: photo.loading

    implicitWidth: 52
    implicitHeight: 52

    Item {
        anchors.fill: parent
        opacity: root.reached ? 1 : 0.35

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "#141216"
            border.width: 1
            border.color: Qt.alpha(root.tierColor, 0.85)
        }

        Repeater {
            model: Math.max(0, Math.floor((root.width / 2 * 0.54 - 2) / 3))

            Rectangle {
                required property int index
                readonly property real size: root.width * 0.46 + (index + 1) * 6
                anchors.centerIn: parent
                width: size
                height: size
                radius: size / 2
                color: "transparent"
                border.width: 0.6
                border.color: "#12FFFFFF"
            }
        }

        Rectangle {
            visible: root.artist === ""
            anchors.centerIn: parent
            width: root.width * 0.38 * 2
            height: width
            radius: width / 2
            color: root.tierColor

            Rectangle {
                anchors.centerIn: parent
                width: Math.max(3, root.width * 0.06)
                height: width
                radius: width / 2
                color: "#141216"
            }
        }

        ArtistPhoto {
            id: photo
            visible: root.artist !== ""
            anchors.centerIn: parent
            width: root.width * 0.42
            height: width
            artist: root.artist
        }

        Rectangle {
            visible: root.artist !== ""
            anchors.centerIn: parent
            width: root.width * 0.42 + 3
            height: width
            radius: width / 2
            color: "transparent"
            border.width: 1.5
            border.color: root.tierColor
        }
    }
}
