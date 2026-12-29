import QtQuick
import QtQuick.Controls
import QtQuick.Window

Rectangle {
    id: root
    property string accessibleName: ""
    readonly property bool highlighted: cardMouse.containsMouse || (activeFocus && !mouseFocused)
    property bool mouseFocused: false

    signal clicked()
    signal rightClicked()

    color: "transparent"
    onActiveFocusChanged: if (!activeFocus && Window.active) Qt.callLater(noteFocusLeft)
    function noteFocusLeft() {
        // An open menu hands focus back to whatever the click left it on.
        if (!activeFocus && !Overlay.overlay.visible) mouseFocused = false
    }

    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    Accessible.onPressAction: root.clicked()
    Keys.onReturnPressed: root.clicked()
    Keys.onEnterPressed: root.clicked()
    // Tab-focused cards take Space; click-focused ones leave it to play/pause.
    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier && !root.mouseFocused
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat && !root.mouseFocused) root.clicked() }

    // First, so buttons inside stay above it.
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
