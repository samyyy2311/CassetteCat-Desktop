.pragma library

function escape(text) {
    return String(text || "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
}

function stampMs(minutes, seconds, fraction) {
    const ms = !fraction ? 0 : fraction.length === 1 ? Number(fraction) * 100 : fraction.length === 2 ? Number(fraction) * 10 : Number(fraction.substring(0, 3))
    return (Number(minutes) * 60 + Number(seconds)) * 1000 + ms
}

// Enhanced LRC times each word, as in "<00:12.30>Hello <00:12.80>world<00:13.50>". Returns the plain text and, when
// the line has word times, each word's characters and start time, and when the last word ends if a closing time says.
function timedWords(text, offsetMs) {
    offsetMs = offsetMs || 0
    const pattern = /<(\d{1,2}):(\d{2})(?:\.(\d{1,3}))?>/g
    if (!pattern.test(text))
        return { text: text, words: null }
    pattern.lastIndex = 0
    const words = []
    let plain = ""
    let startMs = -1
    let last = 0
    let match
    const take = chunk => {
        // Qt's JavaScript has no trimStart, so leading space is measured as where the first non-space is.
        const leading = chunk.search(/\S|$/)
        const word = chunk.trim()
        if (word && startMs >= 0) {
            const start = plain.length + leading
            words.push({ start: start, end: start + word.length, startMs: startMs })
        }
        plain += chunk
    }
    while ((match = pattern.exec(text)) !== null) {
        take(text.substring(last, match.index))
        startMs = Math.max(0, stampMs(match[1], match[2], match[3]) + offsetMs)
        last = pattern.lastIndex
    }
    const tail = text.substring(last)
    take(tail)
    const endMs = !tail.trim() && words.length ? startMs : -1
    const trimmed = plain.search(/\S|$/)
    words.forEach(word => { word.start -= trimmed; word.end -= trimmed })
    return { text: plain.trim(), words: words, endMs: endMs }
}

// The lines of an LRC file, in order: { timeMs, text, words, wordsEndMs, restMs }, with restMs only where the file says
// the line ends, or a timeMs of -1 when the lyrics have no
// times at all.
function parseLrc(raw, offsetMs) {
    if (!raw || typeof raw !== "string") return []
    const offsetTag = raw.match(/^\s*\[offset:\s*([+-]?\d+)\s*\]/im)
    // A positive offset in the file brings its lyrics forward.
    const shift = (offsetMs || 0) - (offsetTag ? Number(offsetTag[1]) : 0)
    const timed = []
    const plain = []
    raw.split(/\r\n?|\n/).forEach(row => {
        let rest = row.trim()
        if (!rest || /^\[[a-zA-Z]+:.*\]$/.test(rest)) return
        // A repeated line can be written once with each of its times in front.
        const stamps = []
        let match
        while ((match = rest.match(/^\[(\d{1,3}):(\d{2})(?:[.:](\d{1,3}))?\]\s*/)) !== null) {
            stamps.push(stampMs(match[1], match[2], match[3]))
            rest = rest.substring(match[0].length)
        }
        if (stamps.length === 0) plain.push({ timeMs: -1, text: rest })
        stamps.forEach(stamp => {
            // Word times belong to the first time the line is sung.
            const line = timedWords(rest.trim(), shift + stamp - stamps[0])
            timed.push({ timeMs: Math.max(0, stamp + shift), text: line.text, words: line.words, wordsEndMs: line.endMs })
        })
    })
    // A line without a time in synced lyrics is a credit or a heading, with no moment to show it.
    const sung = []
    timed.sort((a, b) => a.timeMs - b.timeMs).forEach(line => {
        // A time with no text says when the line before it ends.
        if (line.text.length > 0) sung.push(line)
        else if (sung.length > 0 && sung[sung.length - 1].restMs === undefined) sung[sung.length - 1].restMs = line.timeMs
    })
    return sung.length > 0 ? sung : plain
}

// When each word of a line is sung, from its word times or, without them, spread over the line by length.
function wordTimings(line, endMs) {
    if (line.words && line.words.length)
        return line.words.map((word, i) => ({ start: word.start, end: word.end, startMs: word.startMs,
                                              endMs: i + 1 < line.words.length ? line.words[i + 1].startMs
                                                   : line.wordsEndMs >= 0 ? line.wordsEndMs : endMs }))
    const text = String(line.text || "")
    const spans = []
    const pattern = /\S+/g
    let match
    while ((match = pattern.exec(text)) !== null)
        spans.push({ start: match.index, end: match.index + match[0].length })
    const total = spans.reduce((sum, span) => sum + span.end - span.start, 0) || 1
    const duration = Math.max(400, endMs - line.timeMs)
    let sung = 0
    return spans.map(span => {
        const startMs = line.timeMs + duration * sung / total
        sung += span.end - span.start
        return { start: span.start, end: span.end, startMs: startMs, endMs: line.timeMs + duration * sung / total }
    })
}

// "[mm:ss.xx]" as LRC files write it.
function lrcTimestamp(ms) {
    const centis = Math.max(0, Math.round(ms / 10))
    const minutes = Math.floor(centis / 6000)
    const seconds = Math.floor(centis / 100) % 60
    const pad = value => String(value).padStart(2, "0")
    return "[" + pad(minutes) + ":" + pad(seconds) + "." + pad(centis % 100) + "]"
}

// Synced lyrics from plain [lines] and the time each one was tapped.
function toLrc(lines, stampsMs) {
    return lines.map((line, i) => lrcTimestamp(stampsMs[i]) + line.text).join("\n")
}

