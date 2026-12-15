import QtQuick
import QtQuick.Controls

Menu {
    id: root

    property bool offlineBlackout: false

    implicitWidth: 230
    padding: 6
    background: MenuSurface {}
    onAboutToShow: if (!offlineBlackout) speakers.search()

    // Opened from the player bar, it sits above its button and grows upward as speakers are found.
    property real bottomEdge: -1
    onClosed: bottomEdge = -1
    onHeightChanged: if (bottomEdge >= 0) y = Math.max(8, bottomEdge - height)
    function popupAbove(item) {
        popup(item, item.width - implicitWidth, -implicitHeight - 8)
        bottomEdge = y + implicitHeight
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
