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
function withNext(original, current, track, identity) {
    const rest = original.filter(candidate => identity(candidate) !== identity(track))
    const at = rest.findIndex(candidate => identity(candidate) === identity(current))
    return rest.slice(0, at + 1).concat([track], rest.slice(at + 1))
}

// After the song before it and every guest song ahead of it in the queue, so turning shuffle off keeps guests in turn.
function withGuestSong(original, ahead, song, identity, isGuest) {
    const after = new Set(ahead.filter((candidate, index) => isGuest(candidate) || index === ahead.length - 1).map(identity))
    const rest = original.filter(candidate => identity(candidate) !== identity(song))
    let at = -1
    rest.forEach((candidate, index) => {
        if (after.has(identity(candidate))) at = index
    })
    return rest.slice(0, at + 1).concat([song], rest.slice(at + 1))
}
