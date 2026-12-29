import QtQuick
import QtQuick.Controls

Rectangle {
    id: root
    property Menu menu

    radius: 14
    gradient: Gradient {
        GradientStop { position: 0; color: menuTop }
        GradientStop { position: 1; color: menuBottom }
    }
    border.width: 1
    border.color: capBorder

    // Closes once the pointer has moved away. One lying still, as with keyboard use, leaves it open.
    HoverHandler {
        property var lastPosition: null
        parent: root.menu && root.menu.visible ? root.Overlay.overlay : root
        onParentChanged: {
            lastPosition = null
            awayTimer.stop()
        }
        // Leaving the window straight from the menu counts as moving away.
        onHoveredChanged: if (!hovered && lastPosition && parent !== root) awayTimer.start()
        onPointChanged: {
            if (!hovered || parent === root) return
            const position = point.position
            if (root.contains(root.mapFromItem(parent, position))) awayTimer.stop()
            else if (lastPosition && lastPosition !== position && !awayTimer.running) awayTimer.start()
            lastPosition = position
        }
    }

    Timer {
        id: awayTimer
        interval: 1500
        onTriggered: root.menu.close()
    }
}
