.pragma library

// Rows ranked by plays, re-ranked by listening time when asked; equal times keep their play order, which the engine's
// sort alone doesn't.
function rankedBy(rows, byMinutes) {
    if (!byMinutes) return rows
    return rows.map((row, index) => ({ row: row, index: index }))
        .sort((left, right) => right.row.ms - left.row.ms || left.index - right.index)
        .map(entry => entry.row)
}

// The years Rewind's arrows step to from \a year, among \a years newest first: undefined at either end. Away from
// the years, as with days picked, both go back to the latest.
function yearSteps(years, year, daysPicked) {
    const index = daysPicked ? -1 : years.indexOf(year)
    return index < 0 ? { older: years[0], newer: years[0] } : { older: years[index + 1], newer: years[index - 1] }
}

// The days picked after clicking \a date: the first click picks the first day, the next the last, and a third starts
// again. A day before the first moves the first day instead.
function pickDay(from, to, date) {
    if (!from || to) return { from: date, to: null }
    if (date < from) return { from: date, to: null }
    return { from: from, to: date }
}

// The Rewind Home offers on \a date, as {year, month} with months from 0 and -1 for the year, or null. As on the phone:
// a year's from its last day through January, and the month before's from the 2nd to the 15th.
function dueRewind(date) {
    const year = date.getFullYear()
    const month = date.getMonth()
    const day = date.getDate()
    if (month === 11 && day === 31) return { year: year, month: -1 }
    if (month === 0) return { year: year - 1, month: -1 }
    if (day >= 2 && day <= 15) return { year: year, month: month - 1 }
    return null
}
