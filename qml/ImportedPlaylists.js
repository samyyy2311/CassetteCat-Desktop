.pragma library

// Playlists from another service, as {name, trackPaths}. One named like a playlist here, matched in order when several
// share a name, gains the songs it lacks instead of being replaced, so an edited playlist loses nothing and importing
// again adds nothing. A smart playlist's songs come from its rules, so it's never matched.
function withImported(current, imported, newId) {
    const byName = new Map()
    current.filter(playlist => !playlist.rules).forEach(playlist => {
        if (!byName.has(playlist.name)) byName.set(playlist.name, [])
        byName.get(playlist.name).push(playlist.id)
    })
    const seen = new Map()
    const merged = current.slice()
    const added = []
    imported.filter(playlist => playlist.trackPaths.length > 0).forEach(playlist => {
        seen.set(playlist.name, (seen.get(playlist.name) || 0) + 1)
        const matchId = (byName.get(playlist.name) || [])[seen.get(playlist.name) - 1]
        const index = merged.findIndex(existing => existing.id === matchId)
        if (matchId === undefined || index < 0) {
            added.push({ id: newId(), name: playlist.name, trackPaths: [...new Set(playlist.trackPaths)] })
        } else {
            const trackPaths = [...new Set(merged[index].trackPaths.concat(playlist.trackPaths))]
            merged[index] = Object.assign({}, merged[index], { trackPaths: trackPaths })
        }
    })
    return merged.concat(added)
}
