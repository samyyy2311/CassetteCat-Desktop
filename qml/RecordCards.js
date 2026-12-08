.pragma library
.import QtQml as QtQml

// The share cards of the Listening Record, as ListeningRecordPoster draws them, with the record's own words.
//
// A card is {label, art, body, song, tone}. Every card has the cat and its period, the label, at the foot, and differs
// in its body, whose "kind" is one of: total, spotlight, facts, meters, names, summary, rows or progress. A piece of
// art is {track} for a song's cover, or {artist, track} for an artist's photo with the song's cover where there's none.
// The song plays while the card is shown. The colour is the tone'th of the set, or without a tone its art's.

function count(value) {
    return Number(value).toLocaleString(Qt.locale(), "f", 0)
}

function minutesText(ms) {
    return qsTr("%n minute(s)", "", Math.floor(ms / 60000))
}

function playsText(plays) {
    return qsTr("%n play(s)", "", plays)
}

// The hour as the locale writes an hour: "9 PM" or "21:00".
function hourText(hour) {
    const twelveHour = /a/i.test(Qt.locale().timeFormat(QtQml.Locale.ShortFormat))
    return new Date(2000, 0, 1, hour).toLocaleTimeString(Qt.locale(), twelveHour ? "h AP" : "HH:mm")
}

function dayText(at) {
    return new Date(at).toLocaleDateString(Qt.locale(), "d MMM")
}

function monthName(month, format) {
    return Qt.locale().standaloneMonthName(month, format)
}

// The period at the foot of a card: a year's Rewind, a month of one, days picked, or the whole record.
function label(period) {
    if (period.days) return period.days
    if (period.month >= 0) return monthName(period.month, QtQml.Locale.LongFormat) + " " + period.year
    if (period.year) return qsTr("Cassette Rewind ’%1").arg(String(period.year % 100).padStart(2, "0"))
    return qsTr("All time")
}

// Blurs RGBA pixels in place much as a gaussian would, as the phone does: box blurs either way, three times, with the
// edges held rather than faded.
function blurPixels(pixels, width, height) {
    const blurLine = (horizontal) => {
        const source = Array.from(pixels)
        const lines = horizontal ? height : width
        const length = horizontal ? width : height
        const at = (line, position) => 4 * (horizontal ? line * width + position : position * width + line)
        for (let line = 0; line < lines; ++line) {
            for (let position = 0; position < length; ++position) {
                const to = at(line, position)
                for (let channel = 0; channel < 3; ++channel) {
                    let sum = 0
                    for (let step = -2; step <= 2; ++step)
                        sum += source[at(line, Math.min(length - 1, Math.max(0, position + step))) + channel]
                    pixels[to + channel] = sum / 5
                }
                pixels[to + 3] = 255
            }
        }
    }
    for (let pass = 0; pass < 3; ++pass) {
        blurLine(true)
        blurLine(false)
    }
}

// What a card shows, in a line, for screen readers: its period, then what it's about.
function spoken(card) {
    const body = card.body || {}
    const number = counter => (counter.headline || count(counter.value || 0)) + " " + counter.unit
    const titles = section => [section.title].concat(Array.from(section.rows || []).slice(0, 3).map(row => row.title))
    // A list can be ranked by plays or minutes, so its figures say which.
    const ranked = section => [section.title].concat(Array.from(section.rows || []).slice(0, 3)
        .map(row => row.value ? row.title + " " + row.value : row.title))
    const shows = {
        spotlight: () => [body.eyebrow + ": " + body.name],
        facts: () => [body.title].concat(Array.from(body.facts || []).map(fact => fact.label + " " + fact.value)),
        names: () => titles(body.section),
        rows: () => (body.counter ? [number(body.counter)] : []).concat(ranked(body.section)),
        summary: () => [number(body.counter)].concat([body.a, body.b].map(list => (Array.from(list.rows || [])[0] || {}).title).filter(Boolean))
    }[body.kind]
    return [card.label].concat(shows ? shows() : [number(body.counter)]).join(", ")
}

// A song told apart by title and artist, as a song played on both devices counts as one.
function songKey(track) {
    return ((track.title || track.fileName || "") + "\u001f" + (track.artist || "")).toLowerCase()
}

// The index of the largest value above zero, or -1 with none.
function peakIndex(values) {
    let peak = -1
    values.forEach((value, index) => { if (value > 0 && (peak < 0 || value > values[peak])) peak = index })
    return peak
}

// A colour for a card from its art's pixels, RGBA, as {hue, saturation, mono}: the hue of the most colourful pixel
// neither near black nor near white, or no colour for art with hardly any. The same as the phone's.
function artTone(pixels) {
    let count = 0
    let totalSat = 0
    let maxSat = 0
    let accent = null
    const top = [0, 0, 0]
    let topWeight = 0
    const rows = Math.round(Math.sqrt(pixels.length / 4))
    for (let i = 0; i + 3 < pixels.length; i += 4) {
        if (pixels[i + 3] < 128) continue
        const r = pixels[i] / 255
        const g = pixels[i + 1] / 255
        const b = pixels[i + 2] / 255
        const high = Math.max(r, g, b)
        const sat = high > 0 ? (high - Math.min(r, g, b)) / high : 0
        const lum = 0.2126 * r + 0.7152 * g + 0.0722 * b
        totalSat += sat
        ++count
        if (Math.floor(i / 4 / rows) < rows * 0.45) {
            const weight = (1 + sat * 2.5) * Math.max(0.1, 1 - Math.abs(lum - 0.5) * 0.7)
            top[0] += r * weight
            top[1] += g * weight
            top[2] += b * weight
            topWeight += weight
        }
        if (sat > maxSat && lum >= 0.15 && lum <= 0.85) {
            maxSat = sat
            accent = [r, g, b]
        }
    }
    if (count === 0 || (totalSat / count < 0.12 && maxSat < 0.2)) return { hue: 0, saturation: 0.04, mono: true }
    const [r, g, b] = accent || (topWeight > 0 ? top.map(value => value / topWeight) : [0, 0, 0])
    // Pushed to the saturation the phone gives an accent; scaling for brightness after leaves the hue alone.
    const high = Math.max(r, g, b)
    const sat = high > 0 ? (high - Math.min(r, g, b)) / high : 0
    const target = sat > 0.05 ? Math.min(0.72, Math.max(0.28, sat * 1.3)) : 0
    const adjust = value => sat > 0.001 && target > 0.001 ? high - (high - value) * target / sat : value
    const colour = Qt.rgba(adjust(r), adjust(g), adjust(b), 1)
    return { hue: Math.max(0, colour.hslHue), saturation: Math.min(0.8, Math.max(0.45, colour.hslSaturation)), mono: false }
}

/*
 * The record as a story, one idea a card: the minutes, the top artist, song and album each on their own, a few
 * highlights, the busiest month for a year, the hour listened most, the top genres, and everything at once to share
 * last. The record is a period's from the log: its totals, top lists, hours, days and, for a year, its months and new
 * artists.
 */
// What the minutes come to, in a measure that suits how many there are, as on the phone: 45-minute albums, two-hour
// films, ten-hour flights, days, forty-hour weeks, weeks, 30-day months, and past those a share of the year.
function minutesLine(minutes) {
    const each = length => Math.floor(minutes / length)
    // Each measure starts once there's at least one whole of it.
    if (minutes < 45) return ""
    if (minutes < 400) return qsTr("About %n album(s), start to finish", "", each(45))
    if (minutes < 1000) return qsTr("As long as %n film(s), back to back", "", each(120))
    if (minutes < 3000) return qsTr("Enough for %n ten-hour flight(s)", "", each(600))
    if (minutes < 5000) return qsTr("%n whole day(s) of music, no breaks", "", each(1440))
    if (minutes < 10080) return qsTr("More than %n forty-hour week(s) of music", "", each(2400))
    if (minutes < 50000) return qsTr("%n full week(s) of music, day and night", "", each(10080))
    if (minutes < 100000) return qsTr("Over %n month(s) of music, day and night", "", each(43200))
    return qsTr("%1% of a whole year, all music").arg(count(Math.floor(minutes * 100 / 525600)))
}

// When a record starts: its first listen, or the first month the phone's monthly totals cover if that's earlier, as on
// the phone, so the minutes of those totals have their days to go with them.
function recordStart(record) {
    const monthsByYear = record.monthsByYear || {}
    const years = Object.keys(monthsByYear).filter(year => monthsByYear[year].length > 0).map(Number)
    if (years.length === 0) return record.firstListen || 0
    const year = Math.min(...years)
    const first = new Date(year, Math.min(...monthsByYear[year]), 1)
    if (!record.firstListen) return first.getTime()
    // The months count the first listen's own too, which starts the record no earlier than that listen.
    const listen = new Date(record.firstListen)
    return first < new Date(listen.getFullYear(), listen.getMonth(), 1) ? first.getTime() : record.firstListen
}

// The whole record's minutes as a pace: about how much a day since it started, at start (ms).
function sinceLine(minutes, start, now) {
    const first = new Date(start || now.getTime())
    // In calendar days, which aren't all 24 hours where the clocks change.
    const days = (Date.UTC(now.getFullYear(), now.getMonth(), now.getDate())
                  - Date.UTC(first.getFullYear(), first.getMonth(), first.getDate())) / 86400000 + 1
    const perDay = Math.floor(minutes / Math.max(1, days))
    const since = monthName(first.getMonth(), QtQml.Locale.LongFormat) + " " + first.getFullYear()
    // Hours from an hour a day, to the nearest one; minutes under that.
    return perDay >= 60 ? qsTr("About %n hour(s) a day since %1", "", Math.floor((perDay + 30) / 60)).arg(since)
                        : qsTr("About %n minute(s) a day since %1", "", perDay).arg(since)
}

// A Rewind's short name, as "Rewind ’26" or "Rewind · Nov ’26"; picked days go by periodName, as on the phone.
function rewindTitle(recap, periodName) {
    const year = String(recap.year).slice(2)
    return recap.to ? periodName
         : recap.month < 0 ? qsTr("Rewind ’%1").arg(year)
         : qsTr("Rewind · %1 ’%2").arg(monthName(recap.month, QtQml.Locale.ShortFormat)).arg(year)
}

// A period's Rewind to play through: its cards, and what the show says around them. periodName is as "April 2026".
function rewind(recap, periodName) {
    const period = recap.to ? { days: periodName } : { year: recap.year, month: recap.month }
    return {
        cards: overview(label(period), recap, recap.to ? { days: true } : period),
        options: {
            show: true,
            wall: Array.from(recap.topAlbums || []).slice(0, 24).map(row => row.track),
            heading: qsTr("Your %1,\nrewound.").arg(periodName),
            title: rewindTitle(recap, periodName)
        }
    }
}

function overview(cardLabel, record, period) {
    const songs = Array.from(record.topSongs || [])
    const artists = Array.from(record.topArtists || [])
    const albums = Array.from(record.topAlbums || [])
    const genres = Array.from(record.topGenres || []).filter(genre => genre.name.toLowerCase() !== "unknown")
    const totalMs = Math.max(1, record.listenedMs || 0)
    const minutes = Math.floor((record.listenedMs || 0) / 60000)
    // A few seconds of listening reads as under a minute rather than none.
    const minutesCounter = caption => record.listenedMs > 0 && minutes < 1
        ? { headline: qsTr("Under a minute"), unit: qsTr("of music"), caption: caption }
        : { value: minutes, unit: qsTr("minutes of music"), caption: caption }
    // A small share keeps a decimal, so a song played now and then doesn't read as none at all.
    const percentOf = ms => {
        const percent = ms * 100 / totalMs
        return qsTr("%1%").arg(Number(percent).toLocaleString(Qt.locale(), "f", percent < 10 ? 1 : 0))
    }
    // Minutes, plays and share of the whole, as a spotlight's three figures.
    const figures = row => [
        { label: qsTr("minutes"), value: count(Math.floor(row.listenedMs / 60000)) },
        { label: qsTr("plays"), value: count(row.plays) },
        { label: qsTr("of your listening"), value: percentOf(row.listenedMs) }
    ]
    const artistArt = row => ({ artist: row.name, track: row.track })
    const topSong = songs[0] || null
    const topArtist = artists[0] || null
    const topAlbum = albums[0] || null
    const hourly = Array.from(record.hourlyMs || [])
    const peakHour = peakIndex(hourly)
    const peak = peakHour >= 0 ? hourText(peakHour) : ""

    // A different top song on each card, in rank order; the top song's own card keeps the first, and the artist's
    // and album's play their own. Only songs on this computer can play: one heard only on the phone has no file.
    const playable = track => !!track.filePath
    const topPlayable = (songs.find(row => playable(row.track)) || { track: null }).track
    const used = new Set(topPlayable ? [songKey(topPlayable)] : [])
    // Split as LibraryController::splitArtists does, so "Band feat. Singer" counts for both and "Art" not for "Artemis".
    const artistNames = artist => (artist || "").split(/\s*(?:[,&;/]|\b(?:feat|ft)\b\.?|\bfeaturing\b)\s*/i)
        .map(name => name.trim().toLowerCase())
    const nextSong = preferred => {
        const found = (preferred || []).concat(songs.map(row => row.track)).filter(playable).find(track => {
            const fresh = !used.has(songKey(track))
            used.add(songKey(track))
            return fresh
        })
        return found || topPlayable
    }

    // A year or a month is named, to say the minutes were in it.
    const span = !period || period.days || period.allTime ? ""
               : period.month >= 0 ? monthName(period.month, QtQml.Locale.LongFormat) : String(period.year)
    const cards = []
    cards.push({
        art: [],
        body: {
            kind: "total",
            eyebrow: qsTr("You listened for"),
            counter: record.listenedMs > 0 && minutes < 1 ? minutesCounter("")
                : { value: minutes, unit: span ? qsTr("minutes in %1").arg(span) : qsTr("minutes of music"),
                    caption: period && period.allTime ? sinceLine(minutes, recordStart(record), new Date()) : minutesLine(minutes) },
            // What the minutes went to, running past in bands: the top albums' covers and the top artists' faces.
            covers: albums.filter(row => row.plays > 0).slice(0, 8).map(row => ({ track: row.track })),
            faces: artists.filter(row => row.plays > 0).slice(0, 8).map(artistArt)
        },
        song: nextSong()
    })
    if (topArtist) cards.push({
        art: [artistArt(topArtist)],
        body: {
            kind: "spotlight",
            eyebrow: qsTr("The artist you kept coming back to"),
            name: topArtist.name,
            details: [qsTr("#1 of %1 artists").arg(count(record.artistCount || artists.length))],
            stats: figures(topArtist)
        },
        song: nextSong(songs.map(row => row.track).filter(track => artistNames(track.artist).includes(topArtist.name.toLowerCase())))
    })
    if (topSong) {
        // The top song in front of the next four, one cover an album.
        const albumsSeen = new Set()
        const fan = songs.filter(row => {
            const key = (row.track.album || "") + "\u001f" + (row.track.artist || "")
            if (albumsSeen.has(key)) return false
            albumsSeen.add(key)
            return true
        }).slice(0, 5)
        cards.push({
            art: fan.map(row => ({ track: row.track })),
            body: {
                kind: "spotlight",
                covers: "fan",
                eyebrow: qsTr("The song you couldn't skip"),
                name: topSong.track.title || topSong.track.fileName || "",
                details: [topSong.track.artist || "", qsTr("#1 of %1 songs").arg(count(record.songCount || songs.length))],
                stats: figures(topSong),
                next: songs.slice(1, 5).map(row => ({ title: row.track.title || row.track.fileName || "", detail: row.track.artist || "" }))
            },
            song: topPlayable
        })
    }
    if (topAlbum) cards.push({
        art: albums.slice(0, 6).map(row => ({ track: row.track })),
        body: {
            kind: "spotlight",
            covers: "mosaic",
            eyebrow: qsTr("The album you lived in"),
            name: topAlbum.name,
            details: [topAlbum.track.artist || "", qsTr("#1 of %1 albums").arg(count(record.albumCount || albums.length))],
            stats: figures(topAlbum),
            next: albums.slice(1, 5).map(row => ({ title: row.name, detail: row.track.artist || "" }))
        },
        song: nextSong(songs.map(row => row.track).filter(track => track.album === topAlbum.name).concat([topAlbum.track]))
    })

    const facts = []
    const busiestDay = record.busiestDay || {}
    if (busiestDay.at) facts.push({
        label: qsTr("Your biggest day"),
        value: dayText(busiestDay.at),
        detail: minutesText(busiestDay.ms),
        art: busiestDay.track && busiestDay.track.title ? { track: busiestDay.track } : null
    })
    const run = record.longestRun || {}
    if ((record.longestStreak || 0) > 1) facts.push({
        label: qsTr("Longest streak"),
        value: qsTr("%n day(s)", "", record.longestStreak),
        detail: dayText(run.from) + " – " + dayText(run.to),
        art: run.track && run.track.title ? { track: run.track } : null
    })
    const newArtists = Array.from(record.newArtists || [])
    facts.push(newArtists.length > 0
        ? { label: qsTr("New artists found"), value: count(newArtists.length), detail: "", art: artistArt(newArtists[0]) }
        : { label: qsTr("Artists you played"), value: count(record.artistCount || artists.length), detail: "", art: null,
            faces: artists.filter(row => row.plays > 0).slice(0, 4).map(artistArt) })
    if (genres.length > 0) {
        // Its top song other than the record's, which has a card of its own.
        const genreSong = songs.find(row => (row.track.genre || "").toLowerCase() === genres[0].name.toLowerCase()
                                            && row !== topSong)
        facts.push({
            label: genres[0].name,
            value: percentOf(genres[0].listenedMs),
            detail: qsTr("of your listening"),
            art: genreSong ? { track: genreSong.track } : null
        })
    }
    cards.push({ art: [], body: { kind: "facts", title: qsTr("The highlights"), facts: facts.slice(0, 4) }, song: nextSong() })

    const months = Array.from(record.months || [])
    // A month's recap carries its whole year's months too, which aren't its own to show.
    if (months.length === 12 && !(record.month >= 0)) {
        const busiest = peakIndex(months)
        const top = busiest >= 0 ? Array.from(record.monthTopSongs || [])[busiest] : null
        const busiestSong = top && top.track ? top.track : null
        const monthLong = busiest < 0 ? "" : monthName(busiest, QtQml.Locale.LongFormat)
        // The whole record's months are its latest year's, so the year is named, as on the phone.
        const monthsYear = record.year === undefined ? record.monthsYear : record.year
        if (busiestSong) used.add(songKey(busiestSong))
        cards.push({
            art: [],
            body: {
                kind: "meters",
                // The month leads; with none busier than another, the minutes do.
                counter: busiest >= 0
                    ? { value: Math.floor(months[busiest] / 60000), unit: qsTr("your busiest month of %1").arg(monthsYear),
                        caption: qsTr("%1 of music in it").arg(minutesText(months[busiest])), headline: monthLong }
                    : { value: minutes, unit: qsTr("minutes of music"), caption: "" },
                values: months,
                labels: months.map((ms, month) => monthName(month, QtQml.Locale.ShortFormat)),
                peak: busiest >= 0 ? minutesText(months[busiest]) : "",
                repeatLabel: busiest >= 0 ? qsTr("On repeat in %1").arg(monthLong) : "",
                repeat: busiestSong ? { title: busiestSong.title || "", detail: busiestSong.artist || "", art: { track: busiestSong } } : null
            },
            song: busiestSong && playable(busiestSong) ? busiestSong : nextSong()
        })
    }
    cards.push({
        art: [],
        body: {
            kind: "meters",
            // The hour leads; with no single listens to place in the day, the days listened do.
            counter: peak ? { value: 0, unit: qsTr("is when you listen most"), caption: "", headline: peak }
                          : { value: record.daysListened || 0, unit: qsTr("days with music"), caption: "" },
            values: hourly,
            labels: hourly.map((ms, hour) => hourText(hour).toUpperCase()),
            peak: peak,
            repeatLabel: "",
            repeat: null
        },
        song: nextSong()
    })
    if (genres.length >= 3) cards.push({
        art: [],
        body: {
            kind: "names",
            section: {
                title: qsTr("Your genres, ranked"),
                rows: genres.slice(0, 10).sort((a, b) => b.listenedMs - a.listenedMs)
                    .map(genre => ({ title: genre.name, value: minutesText(genre.listenedMs) })),
                shown: 10
            }
        },
        song: nextSong()
    })
    const summaryFacts = []
    if (genres.length > 0) summaryFacts.push({ label: qsTr("Your sound"), value: genres[0].name })
    if (peak) summaryFacts.push({ label: qsTr("Your hour"), value: peak })
    summaryFacts.push({ label: qsTr("Days with music"), value: count(record.daysListened || 0) })
    cards.push({
        art: albums.slice(0, 5).map(row => ({ track: row.track })),
        body: {
            kind: "summary",
            counter: minutesCounter(""),
            a: { title: qsTr("Top Artists"), rows: artists.slice(0, 5).map(row => ({ title: row.name })), shown: 5 },
            b: { title: qsTr("Top Songs"), rows: songs.slice(0, 5).map(row => ({ title: row.track.title || row.track.fileName || "" })), shown: 5 },
            facts: summaryFacts
        },
        song: topPlayable
    })
    // Each card of the set in its own colour, in turn.
    return cards.map((card, index) => Object.assign(card, { label: cardLabel, tone: index }))
}

/*
 * One of the top lists, ranked as its tab ranks it: "songs", "artists" or "albums", as rows of {name, track, plays,
 * ms}, under the period's plays or minutes.
 */
function list(cardLabel, kind, rows, totals, byMinutes) {
    const top = rows.slice(0, 10)
    const title = kind === "artists" ? qsTr("Top Artists") : kind === "albums" ? qsTr("Top Albums") : qsTr("Top Songs")
    const art = row => kind === "artists" ? { artist: row.name, track: row.track } : { track: row.track }
    return {
        label: cardLabel,
        art: top.length > 0 ? [art(top[0])] : [],
        body: {
            kind: "rows",
            counter: byMinutes ? { value: Math.floor((totals.listenedMs || 0) / 60000), unit: qsTr("minutes of music"), caption: "" }
                               : { value: totals.plays || 0, unit: qsTr("plays"), caption: "" },
            section: {
                title: title,
                rows: top.map(row => ({
                    title: kind === "songs" ? row.track.title || row.track.fileName || "" : row.name,
                    detail: kind === "artists" ? "" : row.track.artist || "",
                    value: byMinutes ? minutesText(row.ms) : playsText(row.plays),
                    art: art(row)
                })),
                shown: 5,
                round: kind === "artists"
            }
        },
        song: top.length > 0 ? top[0].track : null
    }
}

// A year's months, each with the song played most in it.
function months(cardLabel, record) {
    const rows = []
    Array.from(record.monthTopSongs || []).forEach((top, month) => {
        if (top && top.track) rows.push({
            title: top.track.title || "",
            detail: top.track.artist || "",
            value: monthName(month, QtQml.Locale.ShortFormat).toUpperCase(),
            art: { track: top.track }
        })
    })
    const title = qsTr("Top Songs by Month")
    return {
        label: cardLabel,
        // Twelve rows need the whole card, so the covers are in the rows rather than across the top.
        art: [],
        body: {
            kind: "rows",
            counter: { value: Math.floor((record.listenedMs || 0) / 60000), unit: qsTr("minutes of music"), caption: "" },
            section: { title: title, rows: rows, shown: 12, round: false }
        },
        song: (rows.find(row => row.art.track.filePath) || { art: {} }).art.track || null
    }
}

// This week's songs so far, as rows of {track, plays}.
function week(cardLabel, songs) {
    const title = qsTr("This Week")
    return {
        label: cardLabel,
        art: songs.length > 0 ? [{ track: songs[0].track }] : [],
        body: {
            kind: "rows",
            counter: { value: songs.reduce((sum, row) => sum + row.plays, 0), unit: qsTr("plays"), caption: "" },
            section: {
                title: title,
                rows: songs.map(row => ({ title: row.track.title || "", detail: row.track.artist || "", value: playsText(row.plays), art: { track: row.track } })),
                shown: 5,
                round: false
            }
        },
        song: songs.length > 0 ? songs[0].track : null
    }
}

// A milestone reached, {kind, threshold, at, artist}, with what it was and when; an artist's shows their photo and
// plays their most played song.
function milestone(cardLabel, reached, song) {
    const what = reached.artist || (reached.kind === "minutes" ? qsTr("Listening time") : qsTr("Songs played"))
    const art = reached.artist ? { artist: reached.artist, track: song } : song ? { track: song } : null
    return {
        label: cardLabel,
        art: art ? [art] : [],
        body: {
            kind: "progress",
            counter: { value: reached.threshold, unit: reached.kind === "minutes" ? qsTr("minutes of music") : qsTr("plays"), caption: what },
            fraction: 1,
            label: qsTr("Reached on %1").arg(new Date(reached.at).toLocaleDateString(Qt.locale(), "d MMM yyyy"))
        },
        song: song
    }
}
