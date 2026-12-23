.pragma library

// Heard songs stay put so Previous still works; upcoming ones return to order, wrapping so none drop.
function unshuffled(queue, currentIndex, original, identity) {
    const position = {}
    original.forEach((track, index) => { position[identity(track)] = index })
    const start = position[identity(queue[currentIndex])] ?? -1
    const rank = track => {
        const index = position[identity(track)]
        return index === undefined ? original.length : (index - start - 1 + original.length) % original.length
    }
    const upcoming = queue.slice(currentIndex + 1).sort((a, b) => rank(a) - rank(b))
    return queue.slice(0, currentIndex + 1).concat(upcoming)
}

// So Play Next survives turning shuffle off.
function withNext(original, current, tracks, identity) {
    const moved = new Set(tracks.map(identity))
    const rest = original.filter(candidate => !moved.has(identity(candidate)))
    const at = rest.findIndex(candidate => identity(candidate) === identity(current))
    return rest.slice(0, at + 1).concat(tracks, rest.slice(at + 1))
}

// Ahead of upcoming songs autoplay picked, so songs added by hand play first.
function withAtEnd(queue, current, tracks, picks, identity) {
    const moved = new Set(tracks.map(identity))
    const rest = queue.filter(candidate => !moved.has(identity(candidate)))
    let at = rest.length
    while (at > 0 && picks[identity(rest[at - 1])] && identity(rest[at - 1]) !== identity(current)) at--
    return rest.slice(0, at).concat(tracks, rest.slice(at))
}

// After the song before it and every guest song still to come ahead of it, so turning shuffle off keeps guests in turn.
// Counted from the current song, as turning shuffle off plays on from it and wraps round the original order.
function withGuestSong(original, ahead, song, identity, isGuest, current) {
    const upcoming = ahead.slice(ahead.findIndex(candidate => current && identity(candidate) === identity(current)) + 1)
    const after = new Set(upcoming.filter((candidate, index) => isGuest(candidate) || index === upcoming.length - 1).map(identity))
    const rest = original.filter(candidate => identity(candidate) !== identity(song))
    const start = current ? rest.findIndex(candidate => identity(candidate) === identity(current)) : -1
    let at = start
    let furthest = -1
    rest.forEach((candidate, index) => {
        const distance = (index - start - 1 + rest.length) % rest.length
        if (after.has(identity(candidate)) && distance > furthest) {
            furthest = distance
            at = index
        }
    })
    return rest.slice(0, at + 1).concat([song], rest.slice(at + 1))
}
