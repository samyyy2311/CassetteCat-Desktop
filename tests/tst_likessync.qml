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
}
