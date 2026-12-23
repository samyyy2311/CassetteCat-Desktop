import QtQuick

Item {
    id: root

    property bool playing: false
    // Now Playing lifts the arm while paused; elsewhere it stays on the record.
    property bool liftsTonearm: false

    // Positions are fractions of the whole picture.
    component Part : Image {
        property real partX: 0
        property real partY: 0
        property real partWidth: 1
        property real partHeight: 1
        x: composition.width * partX
        y: composition.height * partY
        width: composition.width * partWidth
        height: composition.height * partHeight
        sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
        sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
        asynchronous: true
        smooth: true
    }

    Item {
        id: composition
        anchors.centerIn: parent
        width: Math.min(root.width, root.height)
        height: width

        Part {
            source: "qrc:/qt/qml/CassetteCat/assets/vinyl_record.png"
        }

        // Only the label turns, so the light on the grooves stays put.
        Part {
            source: "qrc:/qt/qml/CassetteCat/assets/vinyl_label.png"
            partX: 0.31481
            partY: 0.36481
            partWidth: 0.3
            partHeight: 0.3

            RotationAnimator on rotation {
                from: 0
                to: 360
                duration: 6000
                loops: Animation.Infinite
                running: root.playing && root.visible
            }
        }

        Part {
            source: "qrc:/qt/qml/CassetteCat/assets/vinyl_tonearm.png"
            partX: 0.85
            partY: 0.03333
            partWidth: 0.12685
            partHeight: 0.78519
            transform: Rotation {
                origin.x: composition.width * 0.055
                origin.y: composition.height * 0.13167
                angle: root.playing || !root.liftsTonearm ? 12.6 : 0
                Behavior on angle {
                    NumberAnimation { duration: 450; easing.type: Easing.InOutQuad }
                }
            }
        }
    }
}
