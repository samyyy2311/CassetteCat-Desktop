import QtQuick
import QtTest
import "../qml/LikesSync.js" as LikesSync

TestCase {
    name: "LikesSync"

    readonly property var localCopy: ({ filePath: "C:/Music/Far.mp3", title: "Far", artist: "Bo" })

    function test_a_favourite_on_an_unloaded_server_keeps_its_love() {
        // Liked only on the server copy, which hasn't loaded, so the local copy looks unliked.
        compare(LikesSync.tracksToUnloveFrom(["jellyfin:home/item1"], [undefined], [localCopy]), [])
    }

    function test_unloves_once_every_favourite_is_found() {
        const serverCopy = { filePath: "jellyfin:home/item1", title: "Far", artist: "Bo" }
        compare(LikesSync.tracksToUnloveFrom(["jellyfin:home/item1"], [serverCopy], [localCopy]), [localCopy])
    }

    function test_a_missing_local_file_doesnt_stop_unloves() {
        compare(LikesSync.tracksToUnloveFrom(["c:/music/gone.mp3"], [undefined], [localCopy]), [localCopy])
    }

    function keyOf(track) { return (track.title + "|" + track.artist).toLowerCase() }

    function test_unliking_one_copy_unlikes_the_others() {
        const local = { filePath: "c:/music/far.mp3", title: "Far", artist: "Bo" }
        const server = { filePath: "jellyfin:home/item1", title: "far", artist: "BO" }
        const other = { filePath: "c:/music/near.mp3", title: "Near", artist: "Bo" }
        const liked = path => path !== "c:/music/near.mp3"
        compare(LikesSync.withOtherLikedCopies([local.filePath], [local], [local, server, other], keyOf, liked),
                [local.filePath, server.filePath])
    }

    function test_copies_already_unliked_or_without_an_artist_are_left_alone() {
        const local = { filePath: "c:/music/far.mp3", title: "Far", artist: "Bo" }
        const server = { filePath: "jellyfin:home/item1", title: "Far", artist: "Bo" }
        compare(LikesSync.withOtherLikedCopies([local.filePath], [local], [local, server], keyOf, () => false),
                [local.filePath])
        const untitled = { filePath: "c:/a/track 01.wav", title: "Track 01", artist: "" }
        const namesake = { filePath: "c:/b/track 01.wav", title: "Track 01", artist: "" }
        compare(LikesSync.withOtherLikedCopies([untitled.filePath], [untitled], [untitled, namesake], keyOf, () => true),
                [untitled.filePath])
    }

    function test_a_server_that_hasnt_loaded_is_left_alone() {
        const local = { filePath: "c:/music/far.mp3", title: "Far", artist: "Bo" }
        // The server's songs aren't in the list yet, so its copy keeps its like.
        compare(LikesSync.withOtherLikedCopies([local.filePath], [local], [local], keyOf, () => true), [local.filePath])
    }
}
