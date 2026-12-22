.pragma library

// A favourite whose server hasn't loaded can't be matched to a song, so the sync would see its local copy as
// unliked and take the love back. Until every favourite is found, the sync only sends loves.
function tracksToUnloveFrom(favoritePaths, foundTracks, libraryTracks) {
    const missingServerSong = favoritePaths.some((path, index) =>
        !foundTracks[index] && /^(subsonic|jellyfin):/i.test(path))
    return missingServerSong ? [] : libraryTracks
}
