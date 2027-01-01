import QtQuick
import QtQuick.Controls

MenuSeparator {
    implicitHeight: visible ? 9 : 0
    padding: 0
    contentItem: Item {
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 10
            anchors.verticalCenter: parent.verticalCenter
            height: 1
            color: borderSubtle
        }
    }
}
