import QtQuick
import QtQuick.Controls

Menu {
    id: root

    property bool offlineBlackout: false

    implicitWidth: 230
    height: Math.min(implicitHeight, window.height - 16)
    padding: 6
    // A press on the button toggles instead of closing and reopening.
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    background: MenuSurface { menu: root }
    onAboutToShow: if (!offlineBlackout) speakers.search()

    // Measured from the button, stopping short of the window's top.
    property bool aboveButton: false
    onClosed: aboveButton = false
    onHeightChanged: if (aboveButton && parent) y = yAbove(parent, height)
    function yAbove(item, menuHeight) {
        return Math.max(8 - item.mapToItem(null, 0, 0).y, -menuHeight - 8)
    }
    function popupAbove(item) {
        if (visible) {
            close()
            return
        }
        popup(item, item.width - implicitWidth, yAbove(item, implicitHeight))
        aboveButton = true
    }

    AppMenuItem {
        text: qsTr("This Computer")
        icon.name: "laptop"
        checked: speakers.activeId === ""
        onTriggered: speakers.choose("")
    }

    Repeater {
        model: root.offlineBlackout ? [] : speakers.speakers

        AppMenuItem {
            required property var modelData
            text: modelData.name
            icon.name: "speaker"
            checked: modelData.id === speakers.activeId
            onTriggered: speakers.choose(modelData.id)
        }
    }

    AppMenuItem {
        visible: root.offlineBlackout || speakers.searching || speakers.speakers.length === 0
        enabled: false
        text: root.offlineBlackout ? qsTr("Speakers are paused by Offline Blackout Mode")
            : speakers.searching ? qsTr("Looking for speakers…")
            : qsTr("No speakers found on this Wi-Fi")
    }
}
