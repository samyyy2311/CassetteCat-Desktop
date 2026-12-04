.pragma library

// Playlists from another service, as {name, trackPaths}. One named like a playlist here, whatever its case, matched in order when several
// share a name, gains the songs it lacks instead of being replaced, so an edited playlist loses nothing and importing
// again adds nothing. A smart playlist's songs come from its rules, so it's never matched.
function withImported(current, imported, newId) {
    const byName = new Map()
    current.filter(playlist => !playlist.rules).forEach(playlist => {
        const name = playlist.name.toLowerCase()
        if (!byName.has(name)) byName.set(name, [])
        byName.get(name).push(playlist.id)
    })
    const seen = new Map()
    const merged = current.slice()
    const added = []
    imported.filter(playlist => playlist.trackPaths.length > 0).forEach(playlist => {
        const name = playlist.name.toLowerCase()
        seen.set(name, (seen.get(name) || 0) + 1)
        const matchId = (byName.get(name) || [])[seen.get(name) - 1]
        const index = merged.findIndex(existing => existing.id === matchId)
        if (matchId === undefined || index < 0) {
            added.push({ id: newId(), name: playlist.name, trackPaths: [...new Set(playlist.trackPaths)] })
        } else {
            const have = new Set(merged[index].trackPaths)
            const missing = [...new Set(playlist.trackPaths)].filter(path => !have.has(path))
            merged[index] = Object.assign({}, merged[index], { trackPaths: merged[index].trackPaths.concat(missing) })
        }
    })
    return merged.concat(added)
}
