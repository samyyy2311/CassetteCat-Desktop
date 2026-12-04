import QtQuick
import QtTest
import "../qml/RecordPeriods.js" as RecordPeriods

TestCase {
    name: "RecordPeriods"

    function test_minutes_rank_by_time_keeping_play_order_for_ties() {
        const rows = [{ id: "a", ms: 10 }, { id: "b", ms: 30 }, { id: "c", ms: 10 }, { id: "d", ms: 30 }]
        compare(RecordPeriods.rankedBy(rows, true).map(row => row.id), ["b", "d", "a", "c"])
        compare(RecordPeriods.rankedBy(rows, false), rows)
        compare(rows.map(row => row.id), ["a", "b", "c", "d"])
    }

    function test_year_arrows_stop_at_the_ends_and_days_go_back_to_the_latest() {
        const years = [2026, 2025, 2023]
        compare(RecordPeriods.yearSteps(years, 2025, false), { older: 2023, newer: 2026 })
        compare(RecordPeriods.yearSteps(years, 2026, false).newer, undefined)
        compare(RecordPeriods.yearSteps(years, 2023, false).older, undefined)
        compare(RecordPeriods.yearSteps(years, 2025, true), { older: 2026, newer: 2026 })
    }

    function test_clicks_pick_the_first_day_then_the_last_then_start_again() {
        const day = date => new Date(2026, 5, date)
        let days = RecordPeriods.pickDay(null, null, day(12))
        compare(days.from, day(12))
        days = RecordPeriods.pickDay(days.from, days.to, day(3))
        compare(days, { from: day(3), to: null })
        days = RecordPeriods.pickDay(days.from, days.to, day(20))
        compare(days, { from: day(3), to: day(20) })
        days = RecordPeriods.pickDay(days.from, days.to, day(25))
        compare(days, { from: day(25), to: null })
    }
}
