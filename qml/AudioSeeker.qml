import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import "PlaybackTime.js" as PlaybackTime

Item {
    id: root
    property int position: 0
    property int duration: 0
    property bool showRemainingTime: true
    property bool playing: false
    property string style: window.seekBarStyle
    property var waveform: []
    signal seekRequested(int positionMs)
    signal remainingToggled(bool value)

    implicitWidth: 400
    implicitHeight: 28

    property color accentColor: window.recordRed
    property color accentHover: window.recordRedHover
    readonly property color recordRed: accentColor
    readonly property color recordRedHover: accentHover
    readonly property string monoFont: (typeof monoFontFamily !== "undefined" && monoFontFamily.length > 0) ? monoFontFamily : "IBM Plex Mono"

    property bool isDragging: false
    property int dragPositionMs: 0

    property bool pendingSeek: false
    property int pendingSeekPos: 0

    Timer {
        id: seekPendingTimer
        interval: 650
        onTriggered: root.pendingSeek = false
    }

    onPositionChanged: {
        if (root.pendingSeek && Math.abs(root.position - root.pendingSeekPos) < 1500) {
            root.pendingSeek = false
            seekPendingTimer.stop()
        }
    }

    // Part of a scroll turn on one song doesn't count towards the next.
    onDurationChanged: trackMouse.wheelTurn = 0

    readonly property int currentPosMs: isDragging ? dragPositionMs : (pendingSeek ? pendingSeekPos : root.position)
    readonly property real progressFraction: (root.duration > 0) ? Math.min(1.0, Math.max(0.0, currentPosMs / root.duration)) : 0.0
    property real shownFraction: progressFraction
    Behavior on shownFraction {
        enabled: !root.isDragging && !root.pendingSeek
        NumberAnimation { duration: 250; easing.type: Easing.Linear }
    }
    readonly property bool active: trackMouse.containsMouse || root.isDragging || root.activeFocus

    // Read out by screen readers, in seconds.
    readonly property int value: Math.round(root.position / 1000)
    readonly property int minimumValue: 0
    readonly property int maximumValue: Math.round(root.duration / 1000)
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: qsTr("Song position")
    Accessible.onIncreaseAction: root.seekBy(5000)
    Accessible.onDecreaseAction: root.seekBy(-5000)
    Keys.onShortcutOverride: event => event.accepted = event.modifiers === Qt.NoModifier
        && (event.key === Qt.Key_Left || event.key === Qt.Key_Right)
    Keys.onLeftPressed: root.seekBy(-5000)
    Keys.onRightPressed: root.seekBy(5000)

    function seekBy(ms) {
        if (root.duration > 0) root.seekRequested(Math.max(0, Math.min(root.duration, root.position + ms)))
    }
    // A song not read yet, or one from a server, shows as a line.
    readonly property string shownStyle: style === "waveform" && waveform.length === 0 ? "line" : style

    // The font is monospaced, so slots sized to this track's length hug the bar without shifting it as time runs.
    TextMetrics {
        id: durationMetrics
        font.family: root.monoFont
        font.pixelSize: 11
        font.weight: Font.Medium
        text: PlaybackTime.formatTime(root.duration)
    }
    TextMetrics {
        id: remainingMetrics
        font: durationMetrics.font
        text: "-" + durationMetrics.text
    }

    RowLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.preferredWidth: Math.ceil(durationMetrics.advanceWidth)
            Layout.alignment: Qt.AlignVCenter
            text: PlaybackTime.formatTime(root.currentPosMs)
            color: root.active ? textPrimary : silverDim
            font.family: root.monoFont
            font.pixelSize: 11
            font.weight: Font.Medium
            horizontalAlignment: Text.AlignLeft
        }

        Item {
            id: trackContainer
            Layout.fillWidth: true
            Layout.preferredHeight: 22
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                id: groove
                visible: root.shownStyle === "line"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: root.active ? 5 : 3
                radius: height / 2
                color: Qt.alpha(textPrimary, 0.16)
                border.width: 1
                border.color: Qt.alpha(textPrimary, 0.06)

                Behavior on height {
                    NumberAnimation { duration: 100; easing.type: Easing.OutQuad }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Math.round(groove.width * root.shownFraction)
                    radius: height / 2
                    color: root.recordRed
                }
            }

            Item {
                id: fader
                visible: root.shownStyle === "fader"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 4

                Canvas {
                    anchors.fill: parent
                    readonly property color tickColor: textPrimary
                    onTickColorChanged: requestPaint()
                    onWidthChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        ctx.fillStyle = Qt.alpha(textPrimary, 0.08)
                        ctx.fillRect(0, 0, width, height)
                        ctx.fillStyle = Qt.alpha(textPrimary, 0.2)
                        for (let x = 0; x < width; x += 6)
                            ctx.fillRect(x, 0, 1, height)
                    }
                }

                Rectangle {
                    width: Math.round(fader.width * root.shownFraction)
                    height: parent.height
                    radius: 2
                    color: root.active ? root.recordRedHover : root.recordRed
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.round(fader.width * root.shownFraction) - width / 2
                    width: root.active ? 12 : 10
                    height: root.active ? 24 : 20
                    radius: 3
                    border.width: root.active ? 1.5 : 1
                    border.color: root.active ? root.recordRed : capBorder
                    gradient: Gradient {
                        GradientStop { position: 0; color: capTop }
                        GradientStop { position: 1; color: capBottom }
                    }

                    Behavior on width { NumberAnimation { duration: 80 } }
                    Behavior on height { NumberAnimation { duration: 80 } }
                }
            }

            Item {
                id: wavy
                visible: root.shownStyle === "wavy"
                anchors.fill: parent
                readonly property real at: width * root.shownFraction
                readonly property real wavelength: 32
                readonly property real gap: 6
                property real amplitude: root.playing && !root.isDragging ? 3 : 0

                Behavior on amplitude { NumberAnimation { duration: 400 } }

                Item {
                    width: Math.max(0, wavy.at - wavy.gap)
                    height: parent.height
                    clip: true

                    Shape {
                        id: wave
                        width: wavy.width + wavy.wavelength
                        height: wavy.height
                        preferredRendererType: Shape.CurveRenderer

                        // The wave slides along rather than being redrawn, and only moves while it shows.
                        NumberAnimation on x {
                            from: 0
                            to: -wavy.wavelength
                            duration: 1600
                            loops: Animation.Infinite
                            running: wavy.visible && root.playing && !root.isDragging && root.Window.visibility !== Window.Minimized && root.Window.visibility !== Window.Hidden
                        }

                        ShapePath {
                            strokeColor: root.recordRed
                            strokeWidth: 4
                            capStyle: ShapePath.RoundCap
                            fillColor: "transparent"

                            PathPolyline {
                                path: {
                                    const points = []
                                    const mid = wave.height / 2
                                    for (let x = 0; x <= wave.width; x += 2)
                                        points.push(Qt.point(x, mid + wavy.amplitude * Math.sin(x / wavy.wavelength * 2 * Math.PI)))
                                    return points
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    x: wavy.at + wavy.gap
                    width: Math.max(0, wavy.width - x)
                    height: 4
                    radius: 2
                    anchors.verticalCenter: parent.verticalCenter
                    color: Qt.alpha(textPrimary, 0.16)
                }

                Rectangle {
                    x: wavy.at - width / 2
                    width: 4
                    height: 20
                    radius: 2
                    anchors.verticalCenter: parent.verticalCenter
                    color: root.recordRed
                }
            }

            Item {
                id: bars
                visible: root.shownStyle === "waveform"
                anchors.fill: parent
                readonly property real slot: width / Math.max(1, root.waveform.length)

                Repeater {
                    model: bars.visible ? root.waveform : []

                    Rectangle {
                        required property int index
                        required property real modelData
                        width: bars.slot * 0.6
                        height: Math.max(width, bars.height * modelData)
                        x: index * bars.slot + (bars.slot - width) / 2
                        anchors.verticalCenter: parent.verticalCenter
                        radius: width / 2
                        color: (index + 0.5) / root.waveform.length <= root.shownFraction
                            ? root.recordRed : Qt.alpha(textPrimary, 0.25)
                    }
                }
            }

            Rectangle {
                id: thumb
                visible: root.shownStyle === "line" || root.shownStyle === "waveform"
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(0, Math.min(trackContainer.width - width, Math.round(trackContainer.width * root.shownFraction) - width / 2))
                width: root.active ? 10 : 0
                height: root.active ? 18 : 0
                radius: 5
                color: textStrong
                border.width: 1.5
                border.color: root.recordRed
                opacity: root.active ? 1.0 : 0.0

                Behavior on opacity { NumberAnimation { duration: 100 } }
                Behavior on width { NumberAnimation { duration: 100; easing.type: Easing.OutQuad } }
                Behavior on height { NumberAnimation { duration: 100; easing.type: Easing.OutQuad } }
            }

            Rectangle {
                id: hoverTooltip
                visible: trackMouse.containsMouse && !root.isDragging && root.duration > 0
                y: -26
                x: Math.max(0, Math.min(trackContainer.width - width, trackMouse.mouseX - width / 2))
                width: hoverText.implicitWidth + 12
                height: 20
                radius: 5
                color: surfaceCardHover
                border.width: 1
                border.color: root.recordRed

                Label {
                    id: hoverText
                    anchors.centerIn: parent
                    text: PlaybackTime.formatTime(Math.floor((trackMouse.mouseX / Math.max(1, trackContainer.width)) * root.duration))
                    color: textPrimary
                    font.family: root.monoFont
                    font.pixelSize: 10
                    font.weight: Font.Bold
                }
            }

            MouseArea {
                id: trackMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor

                function updateDrag(mouseX) {
                    if (root.duration > 0) {
                        const fraction = Math.max(0.0, Math.min(1.0, mouseX / trackContainer.width))
                        root.dragPositionMs = Math.floor(fraction * root.duration)
                    }
                }

                onPressed: mouse => {
                    root.isDragging = true
                    updateDrag(mouse.x)
                }

                onPositionChanged: mouse => {
                    if (root.isDragging) {
                        updateDrag(mouse.x)
                    }
                }

                onReleased: mouse => {
                    if (root.isDragging) {
                        updateDrag(mouse.x)
                        root.pendingSeekPos = root.dragPositionMs
                        root.pendingSeek = true
                        seekPendingTimer.restart()
                        root.isDragging = false
                        root.seekRequested(root.dragPositionMs)
                    }
                }

                onCanceled: {
                    root.isDragging = false
                }

                property real wheelTurn: 0
                onWheel: wheel => {
                    if (root.duration <= 0) return
                    // A touchpad sends many small turns, which add up to one step.
                    wheelTurn += wheel.angleDelta.y
                    const steps = Math.trunc(wheelTurn / 120)
                    if (steps === 0) return
                    wheelTurn -= steps * 120
                    root.seekBy(steps * 5000)
                }
            }
        }

        Label {
            Layout.preferredWidth: Math.ceil(remainingMetrics.advanceWidth)
            Layout.alignment: Qt.AlignVCenter
            text: root.showRemainingTime
                ? PlaybackTime.formatRemaining(root.currentPosMs, root.duration)
                : PlaybackTime.formatTime(root.duration)
            color: (root.active || timeMouse.containsMouse) ? textPrimary : silverDim
            font.family: root.monoFont
            font.pixelSize: 11
            font.weight: Font.Medium
            horizontalAlignment: Text.AlignRight

            MouseArea {
                id: timeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    root.remainingToggled(!root.showRemainingTime)
                }
            }

            AppToolTip {
                targetItem: timeMouse
                text: root.showRemainingTime ? qsTr("Switch to duration") : qsTr("Switch to remaining time")
                visibleTarget: timeMouse.containsMouse
            }
        }
    }
}
