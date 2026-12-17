import QtQuick

// A MouseArea that Tab can also reach and the keyboard can press, with a name for screen readers.
MouseArea {
    id: root
    property string name: ""

    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: root.name
    Accessible.onPressAction: if (root.enabled) root.clicked(null)
    Accessible.onToggleAction: if (root.enabled) root.clicked(null)
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) root.clicked(null) }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) root.clicked(null) }
    // Space presses it rather than reaching the play/pause shortcut.
    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.clicked(null) }

    Rectangle {
        visible: root.activeFocus
        anchors.fill: parent
        radius: root.parent && root.parent.radius !== undefined ? root.parent.radius : 4
        color: "transparent"
        border.width: 2
        border.color: recordRedHover
    }
}
