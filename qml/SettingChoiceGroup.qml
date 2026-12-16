import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingRow {
    id: root
    property var options: []
    property var selectedValue: ""
    property bool forceMenu: false
    readonly property bool useMenu: forceMenu || options.length > 3
    signal optionSelected(var value)

    Item {
        readonly property string rowTitle: root.title
        implicitWidth: root.useMenu ? menuButton.implicitWidth : segmentedControl.implicitWidth
        implicitHeight: root.useMenu ? menuButton.implicitHeight : segmentedControl.implicitHeight

        SettingSegmentedControl {
            id: segmentedControl
            visible: !root.useMenu
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            options: root.options
            selectedValue: root.selectedValue
            onOptionSelected: value => root.optionSelected(value)
        }

        SettingButton {
            id: menuButton
            visible: root.useMenu
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: {
                if (!root.options || root.options.length === 0) return qsTr("Choose")
                for (let i = 0; i < root.options.length; ++i) {
                    const option = root.options[i]
                    const value = (option && typeof option === "object" && "value" in option) ? option.value : option
                    if (root.selectedValue === value || (root.selectedValue !== undefined && value !== undefined && String(root.selectedValue).toLowerCase() === String(value).toLowerCase()))
                        return (option && typeof option === "object" && "label" in option) ? option.label : String(option)
                }
                return qsTr("Choose")
            }
            accessibleName: root.title + ": " + text
            iconName: choicePopup.visible ? "chevron-up" : "chevron-down"
            iconRight: true
            onClicked: {
                if (choicePopup.visible) {
                    choicePopup.close()
                } else {
                    choicePopup.open()
                }
            }
        }

        Popup {
            id: choicePopup
            // Parented to the button so a press on it toggles the popup instead of closing and reopening it.
            parent: menuButton
            // mapToItem() is not tracked by bindings, so the position is computed each time the popup opens.
            // It is placed in window coordinates, then converted to the button's.
            function reposition() {
                const pt = menuButton.mapToItem(Overlay.overlay, 0, 0)
                x = Math.max(10, Math.min(Overlay.overlay.width - width - 10, pt.x + menuButton.width - width)) - pt.x
                y = (pt.y + menuButton.height + height + 10 > Overlay.overlay.height
                    ? Math.max(10, pt.y - height - 4)
                    : pt.y + menuButton.height + 4) - pt.y
            }
            // The choices are built the first time it opens. Built with the page, every dropdown's rows were
            // made up front, and the font list alone draws a row in each installed font.
            property bool listBuilt: false
            // Closes the player view's Escape off while this takes it, as AppDialog does.
            property bool counted: false
            function countOpen(open) {
                if (counted === open || typeof window === "undefined") return
                counted = open
                window.openDialogs += open ? 1 : -1
            }
            onVisibleChanged: countOpen(visible)
            Component.onDestruction: countOpen(false)
            onAboutToShow: {
                listBuilt = true
                reposition()
            }
            width: Math.max(menuButton ? menuButton.width : 160, 220)
            implicitHeight: Math.min(260, Math.max(48, (root.options ? root.options.length * 38 : 0) + 12))
            padding: 6
            modal: false
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

            onOpened: {
                let selIdx = 0
                if (root.options) {
                    for (let i = 0; i < root.options.length; ++i) {
                        const opt = root.options[i]
                        const val = (opt && typeof opt === "object" && "value" in opt) ? opt.value : opt
                        if (root.selectedValue === val || (root.selectedValue !== undefined && val !== undefined && String(root.selectedValue).toLowerCase() === String(val).toLowerCase())) {
                            selIdx = i
                            break
                        }
                    }
                }
                optionList.currentIndex = selIdx
                optionList.positionViewAtIndex(selIdx, ListView.Contain)
                optionList.forceActiveFocus()
            }

            background: MenuSurface {}

            contentItem: ListView {
                id: optionList
                implicitHeight: contentHeight
                clip: true
                model: choicePopup.listBuilt ? root.options : []
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                focus: true
                keyNavigationWraps: true

                Keys.onReturnPressed: event => activateCurrent(event)
                Keys.onEnterPressed: event => activateCurrent(event)
                Keys.onSpacePressed: event => activateCurrent(event)
                Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier

                function activateCurrent(event) {
                    if (currentIndex >= 0 && currentIndex < count) {
                        const item = model[currentIndex]
                        const val = (item && typeof item === "object" && "value" in item) ? item.value : item
                        root.optionSelected(val)
                        choicePopup.close()
                        event.accepted = true
                    }
                }

                delegate: MenuHighlight {
                    id: optItem
                    readonly property var optionValue: (modelData && typeof modelData === "object" && "value" in modelData) ? modelData.value : modelData
                    readonly property string optionLabel: (modelData && typeof modelData === "object" && "label" in modelData) ? modelData.label : String(modelData)
                    readonly property bool isSelected: root.selectedValue !== undefined && optionValue !== undefined && (root.selectedValue === optionValue || String(root.selectedValue).toLowerCase() === String(optionValue).toLowerCase())
                    readonly property bool isCurrent: ListView.isCurrentItem

                    width: optionList.width
                    height: 36
                    highlighted: optMouse.containsMouse || (optItem.isCurrent && optionList.activeFocus)

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: optItem.optionLabel
                            color: optItem.isSelected ? accentText : (optItem.highlighted ? textPrimary : textSecondary)
                            font.family: (modelData && typeof modelData === "object" && modelData.font)
                                || (typeof displayFont !== "undefined" ? displayFont : "Space Grotesk")
                            font.pixelSize: 12
                            font.weight: optItem.isSelected ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }

                        LucideIcon {
                            visible: optItem.isSelected
                            Layout.preferredWidth: 14
                            Layout.preferredHeight: 14
                            icon: "check"
                            color: root.accentColor
                        }
                    }

                    MouseArea {
                        id: optMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            optionList.currentIndex = index
                            root.optionSelected(optItem.optionValue)
                            choicePopup.close()
                        }
                    }
                }
            }
        }
    }
}
