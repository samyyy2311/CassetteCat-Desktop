.pragma library

function formatTime(ms) {
    if (!ms || ms <= 0) return "0:00"
    const totalSec = Math.floor(ms / 1000)
    const s = totalSec % 60
    return Math.floor(totalSec / 60) + ":" + (s < 10 ? "0" : "") + s
}

function formatRemaining(pos, dur) {
    if (!dur || dur <= 0 || pos > dur) return "-0:00"
    return "-" + formatTime(dur - pos)
}
