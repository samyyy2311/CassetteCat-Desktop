.pragma library

// The ladder the whole record and each year climb, in minutes and in plays.
const steps = [100, 500, 1000, 2500, 5000, 10000, 25000, 50000, 100000]

const tiers = [
    { name: "bronze", upTo: 250, color: "#B27A4E" },
    { name: "silver", upTo: 1000, color: "#BFC5CC" },
    { name: "gold", upTo: 5000, color: "#D9AE45" },
    { name: "platinum", upTo: 25000, color: "#9FC3D9" },
    { name: "diamond", upTo: Infinity, color: "#8EE6EE" }
]

function tier(threshold) {
    return tiers.find(t => threshold <= t.upTo)
}

function tierName(name) {
    return { bronze: qsTr("Bronze"), silver: qsTr("Silver"), gold: qsTr("Gold"), platinum: qsTr("Platinum"),
             diamond: qsTr("Diamond") }[name]
}

// The milestone that says most about a record: the highest step, with the ladder's ahead of an artist's.
function best(milestones) {
    let top = null
    for (const milestone of milestones) {
        const weight = milestone.threshold * (milestone.artist ? 1 : 10)
        if (!top || weight > top.threshold * (top.artist ? 1 : 10)) top = milestone
    }
    return top
}

// Each artist's highest milestone, highest first, and the latest first among equals.
function artistShelf(milestones) {
    // Without inherited keys, so an artist called "constructor" is grouped like any other.
    const highest = Object.create(null)
    for (const milestone of milestones) {
        if (!milestone.artist) continue
        const key = milestone.artist.toLowerCase()
        if (!highest[key] || milestone.threshold > highest[key].threshold) highest[key] = milestone
    }
    return Object.values(highest).sort((a, b) => (b.threshold - a.threshold) || (b.at - a.at))
}

// The next step of a ladder not yet reached, or 0 once the top is.
function next(total) {
    return steps.find(step => step > total) || 0
}
