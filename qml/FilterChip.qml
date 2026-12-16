import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property string text: ""
    property string iconName: ""
    property bool selected: false

    signal clicked()

    readonly property color contentColor: selected ? recordRedHover : (chipMouse.containsMouse ? textPrimary : textSecondary)

    implicitWidth: chipContent.implicitWidth + 20
    implicitHeight: 28
    radius: height / 2
    color: "transparent"

    ButtonFace {
        anchors.fill: parent
        hovered: chipMouse.containsMouse
        accented: root.selected
    }

    RowLayout {
        id: chipContent
        anchors.centerIn: parent
        spacing: 6

        LucideIcon {
            visible: root.iconName.length > 0
            Layout.preferredWidth: 12
            Layout.preferredHeight: 12
            icon: root.iconName
            color: root.contentColor
        }

        Label {
            text: root.text
            color: root.contentColor
            font.family: monoFont
            font.pixelSize: 11
            font.weight: root.selected ? Font.Bold : Font.DemiBold
        }
    }

    PressArea {
        id: chipMouse
        anchors.fill: parent
        name: root.text
        Accessible.role: Accessible.RadioButton
        Accessible.checkable: true
        Accessible.checked: root.selected
        onClicked: root.clicked()
    }
}
