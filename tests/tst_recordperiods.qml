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

    function test_a_year_is_due_from_its_last_day_through_january_and_a_month_on_the_next_ones_2nd_to_15th() {
        compare(RecordPeriods.dueRewind(new Date(2026, 11, 31)), { year: 2026, month: -1 })
        compare(RecordPeriods.dueRewind(new Date(2027, 0, 20)), { year: 2026, month: -1 })
        compare(RecordPeriods.dueRewind(new Date(2026, 11, 2)), { year: 2026, month: 10 })
        compare(RecordPeriods.dueRewind(new Date(2026, 1, 15)), { year: 2026, month: 0 })
        compare(RecordPeriods.dueRewind(new Date(2026, 1, 1)), null)
        compare(RecordPeriods.dueRewind(new Date(2026, 11, 16)), null)
    }
}
