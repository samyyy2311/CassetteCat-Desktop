.pragma library

// Card and row labels move "(feat. X)" / "[with X]" from the title to the artist line, so titles fit.
// The stored title stays untouched for search, scrobbling and metadata.
// Only a lowercase "with" names a guest; "(With You)" is part of the title.
const featuring = /\s*[(\[]\s*(?:[Ff][Ee][Aa][Tt]\.?|[Ff][Tt]\.?|[Ff][Ee][Aa][Tt][Uu][Rr][Ii][Nn][Gg]|with)\s+([^)\]]+)[)\]]/
const separators = /\s*(?:,|&|\band\b)\s*/i

function title(track) {
    const full = track.title || ""
    return full.replace(featuring, "").trim() || full
}

function artist(track) {
    const main = track.artist || ""
    const match = (track.title || "").match(featuring)
    if (!match)
        return main
    const known = [main.toLowerCase()].concat(main.toLowerCase().split(separators))
    const guests = match[1].split(separators).filter(name => name && known.indexOf(name.toLowerCase()) < 0)
    if (guests.length === 0)
        return main
    return main ? main + ", " + guests.join(", ") : guests.join(", ")
}

// Leaves out the artist whose page or album is being shown; other credits are kept as written.
function otherArtists(track, omit) {
    const credited = artist(track)
    const names = credited.split(separators).filter(name => name)
    const omitted = (omit || "").toLowerCase().split(separators)
    const others = names.filter(name => omitted.indexOf(name.toLowerCase()) < 0)
    return others.length === names.length ? credited : others.join(", ")
}
