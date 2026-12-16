import QtQuick
import QtTest
import "../qml"

Item {
    width: 400
    height: 400

    QtObject {
        id: colours
        property color surfaceCard: "black"
        property color borderVariant: "grey"
        property color textStrong: "white"
    }

    Item { id: pageBefore; activeFocusOnTab: true; width: 10; height: 10 }

    BottomSheet {
        id: sheet
        appWindow: colours
        onClosed: isOpen = false

        Item { id: first; activeFocusOnTab: true; implicitWidth: 10; implicitHeight: 10 }
        Item { id: second; activeFocusOnTab: true; implicitWidth: 10; implicitHeight: 10 }
    }

    Item { id: pageAfter; activeFocusOnTab: true; width: 10; height: 10 }

    TestCase {
        name: "BottomSheet"
        when: windowShown

        function test_tabStaysInTheSheetAndFocusComesBack() {
            pageAfter.forceActiveFocus()
            sheet.open()
            const seen = []
            for (let i = 0; i < 6; ++i) {
                keyClick(Qt.Key_Tab)
                wait(0)
                verify(!pageBefore.activeFocus && !pageAfter.activeFocus)
                if (first.activeFocus) seen.push("first")
                if (second.activeFocus) seen.push("second")
            }
            compare(seen.slice(0, 3), ["first", "second", "first"])
            first.forceActiveFocus()
            keyClick(Qt.Key_Backtab)
            verify(sheet.activeFocus)
            keyClick(Qt.Key_Backtab)
            verify(second.activeFocus)
            keyClick(Qt.Key_Backtab)
            verify(first.activeFocus)
            sheet.close()
            tryVerify(() => pageAfter.activeFocus)
        }
    }
}
