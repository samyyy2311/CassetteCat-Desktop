import QtQuick
import QtTest
import "../qml"

Item {
    id: root
    property color recordRedHover: "#E0554A"
    property int presses: 0
    property int plays: 0
    width: 200
    height: 100

    Shortcut { sequence: "Space"; onActivated: ++root.plays }
    Shortcut { sequence: "Ctrl+Space"; onActivated: ++root.plays }

    TextInput { id: before; activeFocusOnTab: true }
    PressArea {
        id: area
        width: 50
        height: 50
        name: "Press me"
        onClicked: ++root.presses
    }

    TestCase {
        name: "PressArea"
        when: windowShown

        function init() {
            root.presses = 0
            root.plays = 0
            before.forceActiveFocus()
        }

        function test_keyboard() {
            keyClick(Qt.Key_Tab)
            verify(area.activeFocus, "Tab reaches it")
            keyClick(Qt.Key_Return)
            keyClick(Qt.Key_Space)
            compare(root.presses, 2)
            compare(root.plays, 0, "Space isn't taken by the shortcut")
            keyClick(Qt.Key_Space, Qt.ControlModifier)
            compare(root.plays, 1, "Ctrl+Space still reaches its shortcut")
            compare(root.presses, 2)
        }

        function test_mouse_leaves_focus() {
            mouseClick(area)
            compare(root.presses, 1)
            verify(!area.activeFocus, "a click doesn't take the keyboard's focus")
        }
    }
}
