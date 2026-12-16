import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    property bool isOpen: false
    property int maxWidth: 540
    property int maxHeight: Math.min(parent ? parent.height - 30 : 600, 680)
    property var appWindow: (typeof window !== "undefined") ? window : null
    property color sheetColor: root.appWindow.surfaceCard
    property color sheetBorderColor: root.appWindow.borderVariant

    signal closed()
    // Holds the focus until Tab goes on to the first control inside.
    activeFocusOnTab: true
    // Before the sheet itself comes the page behind, so Shift+Tab goes round to the last control inside.
    Keys.onBacktabPressed: event => {
        event.accepted = activeFocus
        if (!activeFocus) return
        let last = root
        for (let next = nextItemInFocusChain(); next !== root && holds(root, next); next = next.nextItemInFocusChain())
            last = next
        last.forceActiveFocus(Qt.BacktabFocusReason)
    }
    property Item focusBefore: null
    onIsOpenChanged: {
        if (typeof window !== "undefined") window.openDialogs += isOpen ? 1 : -1
        if (isOpen) {
            focusBefore = focusedItem
            forceActiveFocus()
        } else {
            // Nothing that took the focus as the sheet closed, such as a dialog it opened, loses it.
            if (focusBefore && (!focusedItem || focusedItem === Window.contentItem || holds(root, focusedItem)))
                focusBefore.forceActiveFocus()
            focusBefore = null
        }
    }
    Component.onDestruction: if (isOpen && typeof window !== "undefined") --window.openDialogs

    // Tab stays in the sheet; a menu or dialog opened over it keeps its own focus.
    readonly property Item focusedItem: Window.activeFocusItem
    onFocusedItemChanged: Qt.callLater(keepFocus)

    function keepFocus() {
        if (isOpen && focusedItem && !holds(root, focusedItem) && !holds(Overlay.overlay, focusedItem)
                && !(typeof window !== "undefined" && window.openDialogs > 1))
            forceActiveFocus()
    }

    function holds(container, item) {
        for (; item; item = item.parent)
            if (item === container) return true
        return false
    }

    function open() {
        isOpen = true
    }

    // The owner sets isOpen (often through a binding) in response to closed(), so it is not written here.
    function close() {
        if (isOpen) closed()
    }

    default property alias sheetContent: contentColumn.data

    anchors.fill: parent
    visible: isOpen || opacity > 0.005
    enabled: isOpen
    opacity: isOpen ? 1.0 : 0.0
    z: 9999

    Behavior on opacity {
        NumberAnimation { duration: UiConstants.durationStd; easing.type: UiConstants.easingStd }
    }

    Rectangle {
        id: backdrop
        anchors.fill: parent
        color: "#90000000"

        MouseArea {
            anchors.fill: parent
            onClicked: root.close()
            // A scroll the sheet's own list doesn't use, as at its end, would otherwise move the page behind.
            onWheel: wheel => wheel.accepted = true
        }
    }

    Rectangle {
        id: sheetContainer
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 0
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 32, root.maxWidth)
        height: Math.min(root.maxHeight, mainLayout.implicitHeight + 40)
        radius: 24
        color: root.sheetColor
        border.width: 1
        border.color: root.sheetBorderColor
        clip: true

        transform: Translate {
            y: root.isOpen ? 0 : (sheetContainer.height + 60)
            Behavior on y { NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd } }
        }

        MouseArea {
            anchors.fill: parent
            onWheel: wheel => wheel.accepted = true
        }

        ColumnLayout {
            id: mainLayout
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 20
            anchors.bottomMargin: 24
            spacing: 14

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 36
                Layout.preferredHeight: 4
                radius: 2
                color: Qt.alpha(root.appWindow.textStrong, 0.25)
            }

            ColumnLayout {
                id: contentColumn
                Layout.fillWidth: true
                spacing: 12
            }
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.isOpen
        onActivated: root.close()
    }
}
