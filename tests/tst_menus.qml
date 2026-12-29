import QtQuick
import QtQuick.Controls
import QtTest
import "../qml"

Item {
    id: root
    width: 600
    height: 500
    // The app's colours and fonts, which the components read from the window.
    property var window: root
    property color surfaceCardHover: "#333333"
    property color textStrong: "white"
    property color textPrimary: "white"
    property color recordRedHover: "red"
    property color menuTop: "#333333"
    property color menuBottom: "#222222"
    property color capBorder: "#777777"
    property string displayFont: ""
    property int ticks: 0

    ButtonBase {
        id: button
        x: 300
        y: 400
        width: 40
        height: 40
        tooltipText: "Options"
        onClicked: menu.visible ? menu.close() : menu.open()

        Menu {
            id: menu
            implicitWidth: 160
            padding: 6
            y: -height - 8
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
            background: MenuSurface { menu: menu }
            AppMenuItem { text: "One" }
            AppMenuItem { text: "Two" }
        }
    }

    ButtonBase { id: other; x: 500; y: 400; width: 40; height: 40 }

    MouseArea {
        id: hoverArea
        x: 100
        y: 300
        width: 40
        height: 40
        hoverEnabled: true
    }
    AppToolTip { id: tip; targetItem: hoverArea; text: "Now " + root.ticks }

    TestCase {
        name: "Menus"
        when: windowShown

        function init() {
            mouseMove(root, 5, 5)
        }
        function cleanup() {
            menu.close()
            tryCompare(menu, "visible", false)
        }
        function openByMouse() {
            mouseMove(button, 10, 10)
            mouseClick(button, 10, 10)
            tryCompare(menu, "opened", true)
            // The items get their place with the first frame.
            tryVerify(() => menu.height > 32)
        }

        function test_secondPressClosesTheMenu() {
            openByMouse()
            mouseClick(button, 10, 10)
            tryCompare(menu, "visible", false)
        }
        function test_menuClosesOnceThePointerMovesAway() {
            openByMouse()
            mouseMove(root, 40, 40)
            mouseMove(root, 20, 20)
            verify(menu.visible)
            tryCompare(menu, "visible", false, 3000)
        }
        function test_menuStaysWhilePointedAt() {
            openByMouse()
            mouseMove(root, 40, 40)
            mouseMove(root, 20, 20)
            mouseMove(button, 30, -20)
            wait(1800)
            verify(menu.visible)
        }
        function test_menuClosesOnceThePointerLeavesTheWindow() {
            openByMouse()
            mouseMove(button, 20, -20)
            mouseMove(button, 30, -20)
            mouseMove(root, -10, -10)
            tryCompare(menu, "visible", false, 3000)
        }
        function test_menuOpenedByKeyboardStays() {
            menu.open()
            wait(1800)
            verify(menu.visible)
        }
        function test_buttonIsNotLeftLit() {
            openByMouse()
            menu.close()
            tryCompare(menu, "visible", false)
            mouseMove(root, 5, 5)
            tryCompare(button, "isHovered", false)
        }
        function test_keyboardFocusStillLightsTheButton() {
            mouseClick(other, 10, 10)
            mouseMove(root, 5, 5)
            button.forceActiveFocus()
            tryCompare(other, "mouseFocused", false)
            other.forceActiveFocus()
            verify(other.isHovered)
        }
        function test_tooltipWithChangingTextGoesAway() {
            mouseMove(hoverArea, 10, 10)
            tryCompare(tip, "visible", true)
            wait(1000)
            root.ticks++
            tryCompare(tip, "visible", false, 2500)
            root.ticks++
            wait(600)
            verify(!tip.visible)
        }
    }
}
