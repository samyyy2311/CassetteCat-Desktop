import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "PlaybackTime.js" as PlaybackTime

Item {
    id: root
    required property var miniPlayer
    anchors.fill: parent
    visible: root.miniPlayer.mode === "art"

    Cover {
        id: fullCover
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height)
        height: width
        radius: root.miniPlayer.albumArtRadius === 0 ? 0 : (root.miniPlayer.albumArtRadius <= 8 ? 8 : 14)
        fillMode: Image.PreserveAspectCrop
        track: root.miniPlayer.playerController.currentTrack
        keepPreviousArtwork: true
        cacheArtwork: true
    }

    Rectangle {
        anchors.fill: parent
        radius: root.miniPlayer.albumArtRadius === 0 ? 0 : (root.miniPlayer.albumArtRadius <= 8 ? 8 : 14)
        color: root.miniPlayer.surfaceCard
        visible: !(root.miniPlayer.playerController.currentTrack && root.miniPlayer.playerController.currentTrack.filePath)

        Image {
            anchors.centerIn: parent
            width: 64
            height: 64
            source: "qrc:/qt/qml/CassetteCat/assets/cassettecat_icon.png"
            fillMode: Image.PreserveAspectFit
        }
    }

    MouseArea {
        id: artBackgroundDrag
        anchors.fill: parent
        hoverEnabled: true
        property point pressPos
        onPressed: mouse => {
            pressPos = Qt.point(mouse.x, mouse.y);
        }
        onPositionChanged: mouse => {
            const deltaX = Math.abs(mouse.x - pressPos.x);
            const deltaY = Math.abs(mouse.y - pressPos.y);
            if (deltaX > 3 || deltaY > 3)
                root.miniPlayer.startSystemMove();
        }
        onDoubleClicked: root.miniPlayer.restoreRequested()
    }

    HoverHandler {
        id: artHoverHandler
    }
    readonly property bool artHoverActive: artHoverHandler.hovered || artBackgroundDrag.containsMouse || root.miniPlayer.artSeeking || root.miniPlayer.volumePillVisible || keyboardInUse
    // Tab brings the controls up too; a button focused by a click doesn't keep them there.
    readonly property bool keyboardInUse: !!root.miniPlayer.activeFocusItem && root.miniPlayer.activeFocusItem.activeFocusOnTab
        && !root.miniPlayer.activeFocusItem.mouseFocused

    Item {
        id: artOverlays
        anchors.fill: parent
        z: 20

        Rectangle {
            id: artTopControlsPill
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 10
            anchors.rightMargin: 10
            width: artControlsRow.implicitWidth + 8
            height: 28
            radius: 14
            color: Qt.alpha(surfaceSidebar, 0.89)
            border.width: 1
            border.color: "#35FFFFFF"
            z: 20
            opacity: root.artHoverActive ? 1.0 : 0.0

            Behavior on opacity {
                NumberAnimation {
                    duration: 160
                    easing.type: Easing.OutCubic
                }
            }

            Row {
                id: artControlsRow
                anchors.centerIn: parent
                spacing: 2
                padding: 2

                Rectangle {
                    visible: root.miniPlayer.canStayOnTop
                    width: 24; height: 24; radius: 12
                    color: root.miniPlayer.alwaysOnTop ? root.miniPlayer.recordRed : (artPinH.containsMouse ? "#30FFFFFF" : "transparent")
                    scale: artPinH.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Behavior on scale { NumberAnimation { duration: 80 } }

                    LucideIcon {
                        anchors.centerIn: parent
                        width: 12; height: 12
                        icon: "pin"
                        color: root.miniPlayer.alwaysOnTop ? "#FFFFFF" : (artPinH.containsMouse ? "#FFFFFF" : "#C0FFFFFF")
                    }
                    PressArea {
                        id: artPinH
                        anchors.fill: parent
                        name: root.miniPlayer.alwaysOnTop ? qsTr("Unpin from top") : qsTr("Keep on top")
                        onClicked: root.miniPlayer.toggleAlwaysOnTop()
                    }
                    AppToolTip {
                        text: root.miniPlayer.alwaysOnTop ? qsTr("Unpin from top") : qsTr("Keep on top")
                        visibleTarget: artPinH.containsMouse
                        delay: 350
                    }
                }

                Rectangle {
                    width: 24; height: 24; radius: 12
                    color: artMinH.containsMouse ? "#30FFFFFF" : "transparent"
                    scale: artMinH.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Behavior on scale { NumberAnimation { duration: 80 } }

                    LucideIcon {
                        anchors.centerIn: parent
                        width: 12; height: 12
                        icon: "minus"
                        color: artMinH.containsMouse ? "#FFFFFF" : "#C0FFFFFF"
                    }
                    PressArea {
                        id: artMinH
                        anchors.fill: parent
                        name: qsTr("Minimize")
                        onClicked: root.miniPlayer.showMinimized()
                    }
                    AppToolTip {
                        text: qsTr("Minimize")
                        visibleTarget: artMinH.containsMouse
                        delay: 350
                    }
                }

                Rectangle {
                    width: 24; height: 24; radius: 12
                    color: artPopH.containsMouse ? "#30FFFFFF" : "transparent"
                    scale: artPopH.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Behavior on scale { NumberAnimation { duration: 80 } }

                    LucideIcon {
                        anchors.centerIn: parent
                        width: 12; height: 12
                        icon: "pip"
                        color: artPopH.containsMouse ? "#FFFFFF" : "#C0FFFFFF"
                    }
                    PressArea {
                        id: artPopH
                        anchors.fill: parent
                        name: qsTr("Compact mode")
                        onClicked: root.miniPlayer.mode = "compact"
                    }
                    AppToolTip {
                        text: qsTr("Compact mode")
                        visibleTarget: artPopH.containsMouse
                        delay: 350
                    }
                }

                Rectangle {
                    width: 24; height: 24; radius: 12
                    color: artExpandH.containsMouse ? "#30FFFFFF" : "transparent"
                    scale: artExpandH.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Behavior on scale { NumberAnimation { duration: 80 } }

                    LucideIcon {
                        anchors.centerIn: parent
                        width: 12; height: 12
                        icon: "maximize-2"
                        color: artExpandH.containsMouse ? "#FFFFFF" : "#C0FFFFFF"
                    }
                    PressArea {
                        id: artExpandH
                        anchors.fill: parent
                        name: qsTr("Restore full player")
                        onClicked: root.miniPlayer.restoreRequested()
                    }
                    AppToolTip {
                        text: qsTr("Restore full player")
                        visibleTarget: artExpandH.containsMouse
                        delay: 350
                    }
                }

                Rectangle {
                    width: 24; height: 24; radius: 12
                    color: artCloseH.containsMouse ? windowCloseHover : "transparent"
                    scale: artCloseH.pressed ? 0.90 : 1.0
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Behavior on scale { NumberAnimation { duration: 80 } }

                    LucideIcon {
                        anchors.centerIn: parent
                        width: 12; height: 12
                        icon: "x"
                        color: artCloseH.containsMouse ? "#FFFFFF" : "#C0FFFFFF"
                    }
                    PressArea {
                        id: artCloseH
                        anchors.fill: parent
                        name: qsTr("Close miniplayer")
                        onClicked: root.miniPlayer.closeRequested()
                    }
                    AppToolTip {
                        text: qsTr("Close miniplayer")
                        visibleTarget: artCloseH.containsMouse
                        delay: 350
                    }
                }
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 12
            height: 72
            radius: 16
            color: Qt.alpha(surfaceSidebar, 0.85)
            border.width: 1
            border.color: "#30FFFFFF"
            opacity: root.artHoverActive ? 1.0 : 0.0

            Behavior on opacity {
                NumberAnimation {
                    duration: 160
                    easing.type: Easing.OutCubic
                }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 4

                // Sized to this song's length, which takes more room from an hour up.
                TextMetrics {
                    id: durationMetrics
                    font.family: root.miniPlayer.monoFont
                    font.pixelSize: 9
                    text: PlaybackTime.formatTime(root.miniPlayer.playerController.duration)
                }
                TextMetrics {
                    id: remainingMetrics
                    font: durationMetrics.font
                    text: "-" + durationMetrics.text
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 14
                    spacing: 8

                    Label {
                        Layout.preferredWidth: Math.ceil(Math.max(durationMetrics.advanceWidth, implicitWidth))
                        text: PlaybackTime.formatTime(root.miniPlayer.playerController.position)
                        color: "#B0FFFFFF"
                        font.family: root.miniPlayer.monoFont
                        font.pixelSize: 9
                    }

                    Item {
                        id: artSeekItem
                        property real dragFraction: 0
                        readonly property real fraction: {
                            const controller = root.miniPlayer.playerController
                            if (root.miniPlayer.artSeeking) return dragFraction
                            return controller.duration > 0 ? Math.min(1.0, Math.max(0.0, controller.position / controller.duration)) : 0
                        }
                        Layout.fillWidth: true
                        Layout.preferredHeight: 14

                        Rectangle {
                            id: artSeekGroove
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            height: (artSeekAreaM.containsMouse || artSeekAreaM.pressed) ? 3.5 : 2.5
                            radius: height / 2
                            color: "#40FFFFFF"

                            Behavior on height {
                                NumberAnimation {
                                    duration: 80
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: Math.round(artSeekGroove.width * artSeekItem.fraction)
                                radius: height / 2
                                color: root.miniPlayer.recordRed
                            }

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                x: Math.max(0, Math.min(artSeekGroove.width - width, Math.round(artSeekGroove.width * artSeekItem.fraction) - width / 2))
                                width: (artSeekAreaM.containsMouse || artSeekAreaM.pressed) ? 7 : 0
                                height: width
                                radius: width / 2
                                color: "#FFFFFF"
                                opacity: (artSeekAreaM.containsMouse || artSeekAreaM.pressed) ? 1.0 : 0.0
                            }
                        }

                        MouseArea {
                            id: artSeekAreaM
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            preventStealing: true

                            property string pressedPath: ""

                            function dragTo(xPos) {
                                artSeekItem.dragFraction = Math.max(0.0, Math.min(1.0, xPos / artSeekItem.width));
                            }
                            onPressed: mouse => {
                                pressedPath = root.miniPlayer.playerController.currentTrack.filePath || "";
                                dragTo(mouse.x);
                                root.miniPlayer.artSeeking = true;
                            }
                            onPositionChanged: mouse => {
                                if (pressed)
                                    dragTo(mouse.x);
                            }
                            onReleased: {
                                const controller = root.miniPlayer.playerController;
                                // The song can change while the button is held.
                                if (controller.duration > 0 && pressedPath === (controller.currentTrack.filePath || ""))
                                    controller.seek(Math.floor(artSeekItem.dragFraction * controller.duration));
                                root.miniPlayer.artSeeking = false;
                            }
                            onCanceled: root.miniPlayer.artSeeking = false
                        }
                    }

                    Label {
                        Layout.preferredWidth: Math.ceil(remainingMetrics.advanceWidth)
                        text: root.miniPlayer.showRemainingTime ? PlaybackTime.formatRemaining(root.miniPlayer.playerController.position, root.miniPlayer.playerController.duration) : PlaybackTime.formatTime(root.miniPlayer.playerController.duration)
                        color: "#B0FFFFFF"
                        font.family: root.miniPlayer.monoFont
                        font.pixelSize: 9
                        horizontalAlignment: Text.AlignRight
                    }
                }

                MiniPlayerControls {
                    Layout.fillWidth: true
                    miniPlayer: root.miniPlayer
                    showSeeker: false
                }
            }
        }
    }
}
