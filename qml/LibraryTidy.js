.pragma library

const tagFields = ["title", "artist", "album", "year", "trackNumber", "discNumber"]
const tagLabels = { title: qsTr("Title"), artist: qsTr("Artist"), album: qsTr("Album"), year: qsTr("Year"),
                    trackNumber: qsTr("Track"), discNumber: qsTr("Disc") }
const losslessFormats = ["FLAC", "ALAC", "WAV", "AIFF", "APE"]

const numberFields = ["year", "trackNumber", "discNumber"]

// Spelling that differs only in case, quote or dash style, or spacing reads the same, so it isn't a change.
function comparable(value) {
    return String(value || "").toLowerCase()
        .replace(/[\u2018\u2019\u02bc`\u00b4]/g, "'")
        .replace(/[\u201c\u201d]/g, '"')
        .replace(/[\u2010-\u2015]/g, "-")
        .replace(/\s+/g, " ")
        .trim()
}

// "Currents (Deluxe)" extends "Currents" with more words, but "Lovely" doesn't extend "Love".
function extendsWith(whole, start) {
    return whole.length > start.length && whole.startsWith(start) && " ([-:/,.&".includes(whole.charAt(start.length))
}

// What a MusicBrainz match would change in a song; a field the song leaves empty counts as missing.
// With missingNumbersOnly, year, track and disc are only filled in, since editions of an album share a name but
// not their numbering. An album named as MusicBrainz's plus an edition, such as "(Deluxe)", is kept either way.
function tagChanges(song, tags, options) {
    const missingNumbersOnly = !!(options && options.missingNumbersOnly)
    return tagFields
        .filter(field => {
            if (tags[field] === undefined) return false
            const from = comparable(song[field] || "")
            const to = comparable(tags[field])
            if (from === to) return false
            if (missingNumbersOnly && numberFields.includes(field) && from !== "") return false
            // A title that only gains words, such as " - Remix" or " (Live)", belongs to another version of the song.
            if (field === "title" && from !== "" && extendsWith(to, from)) return false
            return !(field === "album" && extendsWith(from, to))
        })
        .map(field => ({ field: field, label: tagLabels[field], from: String(song[field] || ""), to: String(tags[field]) }))
}

// Songs that share a title, artist and album. A title alone, as for a song with no tags, can't tell songs apart. Each group lists the copy to keep first: lossless, then the largest file.
function duplicateGroups(songs) {
    const groups = {}
    songs.forEach(song => {
        const parts = [song.title, song.artist, song.album].map(value => String(value || "").trim().toLowerCase())
        if (!parts[0] || (["", "unknown artist"].includes(parts[1]) && ["", "unknown album"].includes(parts[2]))) return
        const key = parts.join("\u001f")
        groups[key] = (groups[key] || []).concat([song])
    })
    const lossless = song => losslessFormats.includes(String(song.format || "").toUpperCase()) ? 1 : 0
    const size = song => Number(song.fileSize || 0)
    return Object.keys(groups)
        .filter(key => groups[key].length > 1)
        .map(key => groups[key].slice().sort((a, b) => lossless(b) - lossless(a) || size(b) - size(a)))
}

// Play counts with those of removed copies added to the copy kept; keptBy is {removed path: kept path}.
function movedCounts(counts, keptBy) {
    const result = Object.assign({}, counts)
    Object.keys(keptBy).filter(path => result[path]).forEach(path => {
        result[keptBy[path]] = (result[keptBy[path]] || 0) + result[path]
        delete result[path]
    })
    return result
}

// Playlists with each removed copy replaced by the copy kept, or left out where the playlist already has that one.
// identity turns a path into what makes two spellings of it the same file.
function movedInPlaylists(playlists, keptBy, identity) {
    const keptFor = {}
    Object.keys(keptBy).forEach(path => keptFor[identity(path)] = keptBy[path])
    return playlists.map(playlist => {
        const paths = playlist.trackPaths
        if (!Array.isArray(paths) || !paths.some(path => keptFor[identity(path)])) return playlist
        // Which song of the playlist stands for each kept copy, so one listed twice stays listed twice.
        const standsFor = {}
        paths.map(identity).filter(key => !keptFor[key]).forEach(key => standsFor[key] = key)
        const moved = paths.map(path => {
            const key = identity(path)
            const kept = keptFor[key]
            if (!kept) return path
            const keptKey = identity(kept)
            if (!standsFor[keptKey]) standsFor[keptKey] = key
            return standsFor[keptKey] === key ? kept : ""
        })
        return Object.assign({}, playlist, { trackPaths: moved.filter(path => path !== "") })
    })
}
