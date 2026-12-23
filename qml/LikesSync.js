.pragma library

// A server favourite that can't be matched to a song, even by its remembered title and artist, might be any song,
// so until every one is found the sync only sends loves. One missing from its server's complete list is gone instead.
function allServerFavoritesFound(favoritePaths, foundTracks, isGone) {
    return !favoritePaths.some((path, index) => !foundTracks[index]
        && (path.toLowerCase().startsWith("subsonic:") || path.toLowerCase().startsWith("jellyfin:"))
        && !(isGone && isGone(path)))
}

// A server song out of reach has no track, so the title and artist remembered for it stand in, if any.
function withRemembered(tracks, paths, remembered) {
    return tracks.map((track, index) => {
        if (track) return track
        const song = remembered(paths[index])
        return song && song.title ? song : null
    })
}

// Unliking a song unlikes its other liked copies, such as the same song on a server, as the phone and the scrobbling
// accounts know it by title and artist. Songs without both are left as they are, and "Unknown Artist" stands for no
// artist, as untagged files in different folders can share a name. A server that hasn't loaded isn't in tracks, so its
// copy is left alone.
function withOtherLikedCopies(paths, songs, tracks, keyOf, isLiked) {
    const keys = new Set(songs.filter(song => !!song && song.title && song.artist
                                      && song.artist.trim().toLowerCase() !== "unknown artist")
                         .map(keyOf))
    const result = paths.slice()
    for (const track of tracks) {
        if (keys.has(keyOf(track)) && isLiked(track.filePath) && !result.includes(track.filePath))
            result.push(track.filePath)
    }
    return result
}

// A server unlike is kept until a server list shows it taken, as a list requested before it, or a request that failed
// or waited out Offline Blackout, still carries the old like. Liking the song again drops it.
function withServerUnlike(unsent, key, unliked) {
    const result = Object.assign({}, unsent)
    if (unliked) result[key] = true
    else delete result[key]
    return result
}

// What a server list means here: likes to take, kept unlikes to send again, and kept unlikes that are
// settled, because the server took them or the song is liked here again.
// Only a list just fetched from the server answers for an unlike; one rebuilt from the cache or downloads carries
// likes from before it.
function readServerLikes(tracks, unsent, keyOf, isLiked, fetched) {
    const result = { like: [], resend: [], taken: [] }
    for (const track of tracks) {
        const key = keyOf(track.filePath)
        if (!unsent[key]) {
            if (track.isFavorite && !isLiked(track.filePath)) result.like.push(track)
        } else if (isLiked(track.filePath)) {
            // Liked here again without passing through a like, as a restored backup does, so the unlike is void.
            result.taken.push(key)
        } else if (fetched) {
            if (track.isFavorite) result.resend.push(track)
            else result.taken.push(key)
        }
    }
    return result
}

// Song ids belong to one account on one server, so a sign-in or sign-out drops that provider's kept unlikes.
function withoutProvider(unsent, protocol) {
    const result = {}
    for (const key of Object.keys(unsent))
        if (!key.startsWith(protocol + ":")) result[key] = true
    return result
}
