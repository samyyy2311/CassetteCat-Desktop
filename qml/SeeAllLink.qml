import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property int count: 0
    property string text: qsTr("See all %1").arg(count)

    signal clicked()

    readonly property color tint: linkMouse.containsMouse || activeFocus ? recordRedHover : textSecondary

    implicitWidth: content.implicitWidth
    implicitHeight: content.implicitHeight

    Accessible.role: Accessible.Link
    Accessible.name: text
    Accessible.onPressAction: root.clicked()
    activeFocusOnTab: true
    Keys.onReturnPressed: root.clicked()
    Keys.onEnterPressed: root.clicked()
    // Space opens the list rather than reaching the play/pause shortcut.
    Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.clicked() }

    RowLayout {
        id: content
        anchors.fill: parent
        spacing: 4

        Label {
            text: root.text
            color: root.tint
            font.family: bodyFont
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }

        LucideIcon {
            icon: "chevron-right"
            Layout.preferredWidth: 14
            Layout.preferredHeight: 14
            color: root.tint
        }
    }

    MouseArea {
        id: linkMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
