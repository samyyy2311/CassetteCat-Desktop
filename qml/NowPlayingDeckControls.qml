import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root

    required property var appWindow
    required property var playerController

    signal remainingTimeToggled(bool value)

    ColumnLayout {
        id: metadataHeader
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 88
        spacing: 4

        HoverMarqueeLabel {
            Layout.fillWidth: true
            text: root.playerController.currentTrack.title || qsTr("No Track Selected")
            textColor: root.appWindow.textStrong
            fontFamily: root.appWindow.displayFont
            pixelSize: 30
            weight: Font.Bold
            Layout.preferredHeight: 38
        }

        Label {
            id: artistLabel
            Layout.fillWidth: true
            text: {
                if (!root.playerController.currentTrack.title && !root.playerController.currentTrack.filePath) {
                    return qsTr("Select a track to start playback")
                }
                let artist = root.playerController.currentTrack.artist || "Unknown Artist"
                if (root.playerController.currentTrack.album) artist += " • " + root.playerController.currentTrack.album
                return artist
            }
            color: (!root.playerController.currentTrack.title && !root.playerController.currentTrack.filePath)
                ? root.appWindow.textSecondary
                : (artistMouseArea.containsMouse ? root.appWindow.textPrimary : root.appWindow.textSecondary)
            font.family: root.appWindow.displayFont
            font.pixelSize: 15
            font.weight: Font.Medium
            wrapMode: Text.WordWrap
            maximumLineCount: 1
            elide: Text.ElideRight

            Behavior on color { ColorAnimation { duration: 130 } }

            MouseArea {
                id: artistMouseArea
                anchors.fill: parent
                enabled: !!root.playerController.currentTrack.filePath && !root.appWindow.phoneInDock
                hoverEnabled: true
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: root.appWindow.openTrackActionSheet(root.playerController.currentTrack)
            }
        }

        Rectangle {
            id: qualityBadge
            readonly property var format: root.playerController.audioFormat
            readonly property bool lossless: !!format.isLossless
            visible: !!format.badgeLabel && root.appWindow.showFormatBadges
            implicitWidth: badgeText.implicitWidth + 10
            implicitHeight: badgeText.implicitHeight + 3
            radius: 3
            // Solid, for 4.5:1 over any art; a stronger tint drops the red below it.
            color: lossless ? Qt.tint(root.appWindow.surfaceBase, Qt.alpha(root.appWindow.accentText, 0.04))
                            : root.appWindow.surfaceElevated
            border.width: 1
            border.color: activeFocus ? root.appWindow.textPrimary
                : (lossless ? Qt.alpha(root.appWindow.accentText, 0.45) : root.appWindow.borderSubtle)

            activeFocusOnTab: visible
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Audio quality: %1").arg(format.label || "")
            Accessible.onPressAction: root.appWindow.openAudioDetails()
            Keys.onReturnPressed: root.appWindow.openAudioDetails()
            Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier
            Keys.onSpacePressed: root.appWindow.openAudioDetails()

            Label {
                id: badgeText
                anchors.centerIn: parent
                text: qualityBadge.format.badgeLabel || ""
                color: qualityBadge.lossless ? root.appWindow.accentText : root.appWindow.textSecondary
                font.family: root.appWindow.bodyFont
                font.pixelSize: 11
                font.weight: qualityBadge.lossless ? Font.DemiBold : Font.Medium
                font.letterSpacing: 0.3
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.appWindow.openAudioDetails()
            }
        }
    }

    AudioSeeker {
        id: deckSeeker
        anchors.top: metadataHeader.bottom
        anchors.topMargin: 20
        anchors.left: parent.left
        anchors.right: parent.right
        height: 28
        position: root.playerController.position
        duration: root.playerController.duration
        playing: root.playerController.isPlaying
        waveform: root.playerController.waveform
        showRemainingTime: root.appWindow.showRemainingTime
        onSeekRequested: positionMs => root.playerController.seek(positionMs)
        onRemainingToggled: value => root.remainingTimeToggled(value)
    }

    RowLayout {
        id: deckTransportRow
        anchors.top: deckSeeker.bottom
        anchors.topMargin: 24
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 0

        Item { Layout.fillWidth: true }

        RowLayout {
            // The buttons take 260; in a narrow window the gaps close up.
            spacing: Math.min(18, (root.width - 260) / 4)

            TransportButton {
                buttonSize: 42
                iconName: "shuffle"
                visible: !root.appWindow.phoneInDock
                accented: root.playerController.shuffleEnabled
                tooltipText: root.playerController.shuffleEnabled ? qsTr("Shuffle On") : qsTr("Shuffle Off")
                onClicked: root.appWindow.toggleQueueShuffle()
            }

            TransportButton {
                buttonSize: 52
                iconName: "skip-back"
                iconColor: root.appWindow.textPrimary
                tooltipText: qsTr("Previous")
                onClicked: root.appWindow.shownPrevious()
            }

            TransportButton {
                buttonSize: 72
                iconName: root.appWindow.shownPlaying ? "pause" : "play"
                accented: true
                iconColor: root.appWindow.recordRed
                tooltipText: root.appWindow.shownPlaying ? qsTr("Pause") : qsTr("Play")
                onClicked: root.appWindow.phoneInDock ? root.playerController.togglePlay() : root.appWindow.playOrPause()
            }

            TransportButton {
                buttonSize: 52
                iconName: "skip-forward"
                iconColor: root.appWindow.textPrimary
                tooltipText: qsTr("Next")
                onClicked: root.appWindow.shownNext()
            }

            TransportButton {
                buttonSize: 42
                iconName: root.appWindow.repeatMode === 2 ? "repeat-1" : "repeat"
                visible: !root.appWindow.phoneInDock
                accented: root.appWindow.repeatMode > 0
                iconColor: root.appWindow.repeatMode > 0 ? root.appWindow.recordRed : root.appWindow.textPrimary
                tooltipText: root.appWindow.repeatMode === 2 ? qsTr("Repeat Track") : (root.appWindow.repeatMode === 1 ? qsTr("Repeat All") : qsTr("Repeat Off"))
                onClicked: root.appWindow.toggleRepeat()
            }
        }

        Item { Layout.fillWidth: true }
    }

    RowLayout {
        anchors.top: deckTransportRow.bottom
        anchors.topMargin: 20
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 0

        Item { Layout.fillWidth: true }

        VolumeControl {
            Layout.preferredWidth: 200
            volume: root.playerController.volume
            onVolumeAdjusted: value => {
                if (root.appWindow && root.appWindow.setShownVolume) root.appWindow.setShownVolume(value)
                else root.playerController.setVolume(value)
            }
        }

        Item { Layout.fillWidth: true }
    }
}
