import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property var appWindow
    required property var playerController
    anchors.fill: parent
    visible: opacity > 0.001
    opacity: appWindow.nowPlayingMode === "queue" ? 1.0 : 0.0
    scale: appWindow.nowPlayingMode === "queue" ? 1.0 : 0.97
    enabled: appWindow.nowPlayingMode === "queue"

    Behavior on opacity {
        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
    }
    Behavior on scale {
        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
    }

    QueueModel {
        id: queueModel
        // Scrolls while prebuilt, so the kept rows surround the current song.
        onRebuilt: if (root.visible || !root.appWindow.queueRowsPrimed) Qt.callLater(root.scrollToCurrentTrack)
    }

    // Closed, rows stay, so reopening moves only changed rows.
    Binding {
        target: queueModel
        property: "entries"
        value: root.appWindow.queueEntries
        when: root.appWindow.queueEntriesNeeded
        restoreMode: Binding.RestoreNone
    }

    function scrollToCurrentTrack() {
        const current = queueModel.entries.findIndex(entry => entry.type === "current")
        if (current >= 0) {
            queueListView.currentIndex = current
            queueListView.positionViewAtIndex(current, ListView.Center)
        }
        if (!root.visible) {
            // Hidden, rows would wait for a layout that never comes.
            queueListView.forceLayout()
            appWindow.queueRowsPrimed = true
        }
    }

    onVisibleChanged: {
        if (visible) Qt.callLater(scrollToCurrentTrack)
    }

    Connections {
        target: root.playerController
        function onCurrentTrackChanged() {
            if (root.visible) Qt.callLater(root.scrollToCurrentTrack)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        AppListView {
            id: queueListView
            activeFocusOnTab: true
            onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: queueModel
            spacing: 4
            bottomMargin: 32
            onContentYChanged: loadNearEnd()
            onContentHeightChanged: loadNearEnd()
            onHeightChanged: loadNearEnd()

            function loadNearEnd() {
                if (contentY + 3 * height > originY + contentHeight) Qt.callLater(root.appWindow.showMoreQueue)
            }

            // A row recycled mid-slide can stay drawn over another.
            reuseItems: moving
            ScrollBar.vertical: AutoHideScrollBar { anchors.rightMargin: 8 }

            move: Transition { NumberAnimation { property: "y"; duration: UiConstants.durationStd; easing.type: UiConstants.easingStd } }
            displaced: Transition { NumberAnimation { property: "y"; duration: UiConstants.durationStd; easing.type: UiConstants.easingStd } }

            delegate: QueueTrackRow {
                width: ListView.view ? ListView.view.width - 24 : 0
                entry: queueModel.entryByKey[model.key] || ({})
                removeEnabled: entry.queueEditable === true
                playNextEnabled: entry.queueEditable === true
                reorderEnabled: entry.queueEditable === true
                onTrackActivated: track => root.appWindow.playFromQueue(track)
                onPlayNextRequested: track => root.appWindow.moveQueuedTrackNext(track)
                onTrackRemovalRequested: track => root.appWindow.removeQueuedTrack(track)
                onTrackReorderRequested: (srcTrack, targetTrack, srcIndex, targetIndex) => root.appWindow.reorderQueuedTrack(srcTrack, targetTrack, srcIndex, targetIndex)
            }
        }
    }
}
