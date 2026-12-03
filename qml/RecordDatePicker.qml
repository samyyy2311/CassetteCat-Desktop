import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "RecordPeriods.js" as RecordPeriods

// Picks the days Rewind covers, from the first listen to today: a month at a time, stepped by month or by year,
// clicking the first day and then the last. A third click starts again.
AppDialog {
    id: root
    property date first: new Date()
    property date shown: new Date()
    property var from: null
    property var to: null
    readonly property var end: to || from
    readonly property date today: dayStart(new Date())
    readonly property int firstMonth: monthIndex(first)
    readonly property int lastMonth: monthIndex(today)

    // The days picked, as the start of the first and of the day after the last, in ms.
    signal picked(var days)

    function dayStart(date) {
        return new Date(date.getFullYear(), date.getMonth(), date.getDate())
    }

    function monthIndex(date) {
        return date.getFullYear() * 12 + date.getMonth()
    }

    function showMonth(index) {
        index = Math.max(firstMonth, Math.min(lastMonth, index))
        shown = new Date(Math.floor(index / 12), index % 12, 1)
    }

    // Opens on the days picked before, or on the year being looked at, ending where it does, or today for this year.
    function openFor(days, year) {
        from = days ? new Date(days.from) : null
        to = days ? dayStart(new Date(days.to - 1)) : null
        showMonth(monthIndex(from || (year < today.getFullYear() ? new Date(year, 11, 1) : today)))
        open()
    }

    function pick(date) {
        const days = RecordPeriods.pickDay(from, to, date)
        from = days.from
        to = days.to
    }

    function rangeText() {
        const thisYear = today.getFullYear()
        const format = date => date.toLocaleDateString(Qt.locale(), date.getFullYear() === thisYear ? "d MMM" : "d MMM yyyy")
        return end.getTime() === from.getTime() ? format(from) : format(from) + " – " + format(end)
    }

    maxWidth: 380

    component Stepper : RowLayout {
        id: stepper
        property string label: ""
        property bool canGoBack: false
        property bool canGoOn: false
        signal back()
        signal forward()

        spacing: 2

        PressDepthIconButton {
            boxSize: 28
            iconSize: 14
            iconName: "chevron-left"
            tint: textSecondary
            enabled: stepper.canGoBack
            opacity: enabled ? 1 : 0.3
            onClicked: stepper.back()
        }

        Label {
            Layout.minimumWidth: 44
            horizontalAlignment: Text.AlignHCenter
            text: stepper.label
            color: textPrimary
            font.family: monoFont
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }

        PressDepthIconButton {
            boxSize: 28
            iconSize: 14
            iconName: "chevron-right"
            tint: textSecondary
            enabled: stepper.canGoOn
            opacity: enabled ? 1 : 0.3
            onClicked: stepper.forward()
        }
    }

    contentItem: ColumnLayout {
        spacing: 14

        DialogHeader {
            iconName: "calendar-days"
            title: qsTr("Pick dates")
            subtitle: root.from ? root.rangeText() : qsTr("Click the first day, then the last.")
        }

        RowLayout {
            Layout.fillWidth: true

            Stepper {
                label: Qt.locale().standaloneMonthName(root.shown.getMonth(), Locale.ShortFormat)
                canGoBack: root.monthIndex(root.shown) > root.firstMonth
                canGoOn: root.monthIndex(root.shown) < root.lastMonth
                onBack: root.showMonth(root.monthIndex(root.shown) - 1)
                onForward: root.showMonth(root.monthIndex(root.shown) + 1)
            }

            Item { Layout.fillWidth: true }

            Stepper {
                label: "" + root.shown.getFullYear()
                canGoBack: root.shown.getFullYear() > root.first.getFullYear()
                canGoOn: root.shown.getFullYear() < root.today.getFullYear()
                onBack: root.showMonth(root.monthIndex(root.shown) - 12)
                onForward: root.showMonth(root.monthIndex(root.shown) + 12)
            }
        }

        // Always six weeks tall, so the dialog keeps its size from month to month.
        Grid {
            id: calendar
            readonly property int firstDay: Qt.locale().firstDayOfWeek
            readonly property int offset: (root.shown.getDay() - firstDay + 7) % 7
            readonly property int length: new Date(root.shown.getFullYear(), root.shown.getMonth() + 1, 0).getDate()
            readonly property real cellWidth: Math.floor(width / 7)
            Layout.fillWidth: true
            columns: 7

            Repeater {
                model: 7

                Label {
                    required property int index
                    width: calendar.cellWidth
                    height: 28
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: Qt.locale().standaloneDayName((calendar.firstDay + index) % 7, Locale.NarrowFormat)
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 12
                }
            }

            Repeater {
                model: 42

                Item {
                    id: cell
                    required property int index
                    readonly property int day: index - calendar.offset + 1
                    readonly property bool inMonth: day >= 1 && day <= calendar.length
                    readonly property date date: new Date(root.shown.getFullYear(), root.shown.getMonth(), day)
                    readonly property bool allowed: inMonth && date >= root.dayStart(root.first) && date <= root.today
                    readonly property bool isEnd: inMonth && root.from !== null
                        && (date.getTime() === root.from.getTime() || date.getTime() === root.end.getTime())
                    readonly property bool inRange: inMonth && root.from !== null && root.end.getTime() !== root.from.getTime()
                        && date >= root.from && date <= root.end
                    width: calendar.cellWidth
                    height: 38

                    // The band runs between the ends, reaching only inward from each.
                    Rectangle {
                        visible: cell.inRange
                        anchors.verticalCenter: parent.verticalCenter
                        x: cell.inRange && cell.date.getTime() === root.from.getTime() ? parent.width / 2 : 0
                        width: cell.isEnd ? parent.width / 2 : parent.width
                        height: 30
                        color: Qt.alpha(recordRed, 0.18)
                    }

                    Rectangle {
                        visible: cell.inMonth
                        anchors.centerIn: parent
                        width: 32
                        height: 32
                        radius: 16
                        color: cell.isEnd ? recordRed : (dayMouse.containsMouse && cell.allowed ? surfaceElevated : "transparent")
                        border.width: !cell.isEnd && cell.date.getTime() === root.today.getTime() ? 1 : 0
                        border.color: recordRed

                        Label {
                            anchors.centerIn: parent
                            text: cell.day
                            color: cell.isEnd ? "#FFFFFF" : cell.allowed ? textPrimary : Qt.alpha(textSecondary, 0.35)
                            font.family: bodyFont
                            font.pixelSize: 13
                        }
                    }

                    MouseArea {
                        id: dayMouse
                        anchors.fill: parent
                        enabled: cell.allowed
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.pick(cell.date)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            Item { Layout.fillWidth: true }

            SettingButton {
                text: qsTr("Cancel")
                onClicked: root.close()
            }

            SettingButton {
                text: qsTr("OK")
                primary: true
                enabled: root.from !== null
                onClicked: {
                    root.picked({
                        from: root.from.getTime(),
                        to: new Date(root.end.getFullYear(), root.end.getMonth(), root.end.getDate() + 1).getTime()
                    })
                    root.close()
                }
            }
        }
    }
}
