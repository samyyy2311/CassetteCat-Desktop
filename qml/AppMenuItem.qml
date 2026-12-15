import QtQuick
import QtQuick.Controls

MenuItem {
    id: item
    implicitHeight: visible ? 32 : 0
    indicator: null

    contentItem: Row {
        spacing: 10
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: 10
        anchors.right: parent.right
        anchors.rightMargin: 10

        LucideIcon {
            visible: item.icon.name.length > 0
            width: 14
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            icon: item.icon.name
            color: item.highlighted || item.checked ? recordRedHover : textPrimary
        }

        Label {
            anchors.verticalCenter: parent.verticalCenter
            // Leaves room for the icon and checkmark, so a long name is cut short instead of pushing them out.
            width: Math.min(implicitWidth, parent.width - (item.icon.name.length > 0 ? 24 : 0) - (item.checked ? 24 : 0))
            elide: Text.ElideRight
            text: item.text
            color: item.highlighted || item.checked ? recordRedHover : textPrimary
            font.family: displayFont
            font.pixelSize: 12
            font.weight: Font.Medium
        }

        LucideIcon {
            visible: item.checked
            width: 14
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            icon: "check"
            color: recordRedHover
        }
    }

    background: MenuHighlight {
        highlighted: item.highlighted
        anchors.fill: parent
        anchors.margins: 2
    }
}
