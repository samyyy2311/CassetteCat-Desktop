import QtQuick
import QtQuick.Controls
import QtQuick.Window

Item {
    id: root
    property string tooltipText: ""
    signal clicked()

    readonly property bool isPressed: mouseArea.pressed
    // Only keyboard focus shows hover, so a clicked button doesn't stay lit.
    readonly property bool isHovered: mouseArea.containsMouse || (root.activeFocus && !root.mouseFocused)
    property bool mouseFocused: false
    // Focus also returns with the window, still from that click.
    onActiveFocusChanged: if (!activeFocus && Window.active) Qt.callLater(noteFocusLeft)
    function noteFocusLeft() {
        // An open menu hands focus back to whatever the click left it on.
        if (!activeFocus && !Overlay.overlay.visible) mouseFocused = false
    }

    Accessible.role: Accessible.Button
    Accessible.name: root.tooltipText
    Accessible.onPressAction: root.clicked()
    activeFocusOnTab: root.opacity > 0
    Keys.onReturnPressed: root.clicked()
    Keys.onEnterPressed: root.clicked()
    // Tab-focused buttons take Space; click-focused ones leave it to play/pause.
    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier && !root.mouseFocused
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat && !root.mouseFocused) root.clicked() }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPressed: {
            root.mouseFocused = true
            root.forceActiveFocus()
            // Gone until the pointer comes back.
            tooltipLoader.active = false
        }
        onClicked: root.clicked()
        onContainsMouseChanged: if (containsMouse) tooltipLoader.active = true
    }

    // Made on first hover: a tooltip per button adds a popup to every row built while scrolling.
    Loader {
        id: tooltipLoader
        active: false
        sourceComponent: AppToolTip {
            targetItem: mouseArea
            text: root.tooltipText
            // Shown only once loaded, so the first hover still waits for the delay.
            visibleTarget: tooltipLoader.status === Loader.Ready && mouseArea.containsMouse
                && root.tooltipText.length > 0
        }
    }
}
