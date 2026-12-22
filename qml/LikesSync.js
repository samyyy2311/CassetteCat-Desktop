.pragma library

// A favourite whose server hasn't loaded can't be matched to a song, so the sync would see its local copy as
// unliked and take the love back. Until every favourite is found, the sync only sends loves.
function tracksToUnloveFrom(favoritePaths, foundTracks, libraryTracks) {
    const missingServerSong = favoritePaths.some((path, index) => !foundTracks[index]
        && (path.toLowerCase().startsWith("subsonic:") || path.toLowerCase().startsWith("jellyfin:")))
    return missingServerSong ? [] : libraryTracks
}

// Unliking a song unlikes its other liked copies, such as the same song on a server, as the phone and the scrobbling
// accounts know it by title and artist. Songs without both are left as they are. A server that hasn't loaded isn't in
// tracks, so its copy is left alone.
function withOtherLikedCopies(paths, songs, tracks, keyOf, isLiked) {
    const keys = new Set(songs.filter(song => !!song && song.title && song.artist).map(keyOf))
    const result = paths.slice()
    for (const track of tracks) {
        if (keys.has(keyOf(track)) && isLiked(track.filePath) && !result.includes(track.filePath))
            result.push(track.filePath)
    }
    return result
}
