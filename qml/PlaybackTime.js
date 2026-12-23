.pragma library

function formatTime(ms) {
    if (!ms || ms <= 0) return "0:00"
    const totalSec = Math.floor(ms / 1000)
    const s = totalSec % 60
    const m = Math.floor(totalSec / 60) % 60
    const h = Math.floor(totalSec / 3600)
    return (h > 0 ? h + ":" + (m < 10 ? "0" : "") : "") + m + ":" + (s < 10 ? "0" : "") + s
}

function formatRemaining(pos, dur) {
    // Live radio has no length.
    if (!dur || dur <= 0) return ""
    if (pos > dur) return "-0:00"
    return "-" + formatTime(dur - pos)
}
