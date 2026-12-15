import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: root
    property string title
    property string backLabel
    signal backRequested()

    Layout.fillWidth: true
    Layout.leftMargin: 20
    Layout.rightMargin: 28
    Layout.topMargin: 12
    Layout.bottomMargin: 8
    spacing: 10

    PressDepthIconButton {
        boxSize: 34
        iconSize: 16
        iconName: "chevron-left"
        tooltipText: root.backLabel
        onClicked: root.backRequested()
    }

    Label {
        Layout.fillWidth: true
        text: root.title
        color: textPrimary
        font.family: displayFont
        font.pixelSize: 20
        font.weight: Font.Bold
    }
}
