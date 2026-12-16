import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AppDialog {
    id: root
    property string title: ""
    property string subtitle: qsTr("This cannot be undone")
    property string message: ""
    property string iconName: ""
    property url imageSource
    property bool destructive: false
    property string confirmText: ""
    property bool confirmEnabled: true
    property string cancelText: qsTr("Cancel")

    signal confirmed()

    maxWidth: 420
    // Return only confirms once Confirm itself has been reached.
    onOpened: cancelButton.forceActiveFocus()

    contentItem: ColumnLayout {
        spacing: 16

        DialogHeader {
            iconName: root.iconName
            imageSource: root.imageSource
            title: root.title
            subtitle: root.subtitle
        }

        Label {
            Layout.fillWidth: true
            text: root.message
            color: textSecondary
            font.family: bodyFont
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 10

            Item { Layout.fillWidth: true }

            SettingButton {
                id: cancelButton
                text: root.cancelText
                onClicked: root.close()
            }

            SettingButton {
                text: root.confirmText
                enabled: root.confirmEnabled
                primary: !root.destructive
                destructive: root.destructive
                onClicked: {
                    root.confirmed()
                    root.close()
                }
            }
        }
    }
}
