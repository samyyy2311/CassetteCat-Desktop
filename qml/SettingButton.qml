import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property string text: ""
    property string iconName: ""
    property bool iconRight: false
    property bool preserveIconColor: false
    property bool primary: false
    property bool destructive: false
    property string accessibleName: text
    signal clicked()

    readonly property color accentColor: recordRed
    readonly property color accentHoverColor: recordRedHover

    implicitWidth: text ? contentRow.implicitWidth + 22 : implicitHeight
    implicitHeight: 32
    radius: height / 2
    readonly property bool highlighted: mouseArea.containsMouse || root.activeFocus
    readonly property color contentColor: root.destructive ? (root.highlighted ? danger : Qt.alpha(danger, 0.9))
        : root.primary ? root.accentHoverColor
        : (root.highlighted ? textPrimary : textSecondary)
    color: "transparent"
    opacity: enabled ? 1 : 0.35
    Accessible.name: root.accessibleName
    Accessible.role: Accessible.Button
    Accessible.onPressAction: if (root.enabled) root.clicked()

    // Only what's drawn sinks when pressed, so a press near the edge still releases on the button.
    Item {
        anchors.fill: parent
        transform: Translate {
            y: mouseArea.pressed ? 2 : 0
            Behavior on y { NumberAnimation { duration: 80; easing.type: Easing.Linear } }
        }

        ButtonFace {
            anchors.fill: parent
            hovered: root.highlighted
            accented: root.primary || root.destructive
            accentColor: root.destructive ? Qt.alpha(danger, 0.6) : root.accentColor
            accentHoverColor: root.destructive ? danger : root.accentHoverColor
            border.width: root.activeFocus ? 2 : root.primary ? 1.5 : 1
        }

        RowLayout {
            id: contentRow
            anchors.centerIn: parent
            spacing: 6

            LucideIcon {
                visible: root.iconName.length > 0 && !root.iconRight
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                Layout.alignment: Qt.AlignVCenter
                icon: root.iconName
                preserveColor: root.preserveIconColor
                color: root.contentColor

                Behavior on color { ColorAnimation { duration: 120 } }
            }

            Label {
                visible: root.text.length > 0
                text: root.text
                color: root.contentColor
                font.family: (typeof displayFont !== "undefined" ? displayFont : "Space Grotesk")
                font.pixelSize: 12
                font.weight: Font.DemiBold
                Layout.alignment: Qt.AlignVCenter

                Behavior on color { ColorAnimation { duration: 120 } }
            }

            LucideIcon {
                visible: root.iconName.length > 0 && root.iconRight
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                Layout.alignment: Qt.AlignVCenter
                icon: root.iconName
                preserveColor: root.preserveIconColor
                color: root.contentColor

                Behavior on color { ColorAnimation { duration: 120 } }
            }
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        enabled: root.enabled
        hoverEnabled: true
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }

    Keys.onReturnPressed: root.clicked()
    Keys.onEnterPressed: root.clicked()
    // Space presses the focused button rather than reaching the play/pause shortcut.
    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.clicked() }
    activeFocusOnTab: true
}
