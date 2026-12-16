import QtQuick
import QtQuick.Window

Rectangle {
    id: root
    property string accessibleName: ""
    readonly property bool highlighted: cardMouse.containsMouse || (activeFocus && !mouseFocused)
    property bool mouseFocused: false

    signal clicked()
    signal rightClicked()

    color: "transparent"
    onActiveFocusChanged: if (!activeFocus && Window.active) mouseFocused = false

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    Accessible.onPressAction: root.clicked()
    Keys.onReturnPressed: root.clicked()
    Keys.onEnterPressed: root.clicked()
    // As a button: Space reached with Tab presses the card, but one focused by a click leaves it to play/pause.
    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier && !root.mouseFocused
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat && !root.mouseFocused) root.clicked() }

    // Declared first so buttons inside a card stay above it.
    MouseArea {
        id: cardMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        onPressed: {
            root.mouseFocused = true
            root.forceActiveFocus()
        }
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                root.rightClicked()
            else
                root.clicked()
        }
    }
}
