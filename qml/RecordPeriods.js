.pragma library

// Equal times keep play order, which the engine's sort doesn't guarantee.
function rankedBy(rows, byMinutes) {
    if (!byMinutes) return rows
    return rows.map((row, index) => ({ row: row, index: index }))
        .sort((left, right) => right.row.ms - left.row.ms || left.index - right.index)
        .map(entry => entry.row)
}

// undefined at either end; away from the years, both return to the latest.
function yearSteps(years, year, daysPicked) {
    const index = daysPicked ? -1 : years.indexOf(year)
    return index < 0 ? { older: years[0], newer: years[0] } : { older: years[index + 1], newer: years[index - 1] }
}

// A day before the first moves the first day instead.
function pickDay(from, to, date) {
    if (!from || to) return { from: date, to: null }
    if (date < from) return { from: date, to: null }
    return { from: from, to: date }
}

// {year, month} with months from 0, -1 for the year. Year from its last day through January; month from the 2nd to the 15th.
function dueRewind(date) {
    const year = date.getFullYear()
    const month = date.getMonth()
    const day = date.getDate()
    if (month === 11 && day === 31) return { year: year, month: -1 }
    if (month === 0) return { year: year - 1, month: -1 }
    if (day >= 2 && day <= 15) return { year: year, month: month - 1 }
    return null
}
