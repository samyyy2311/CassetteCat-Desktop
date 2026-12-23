import QtQuick
import QtTest
import "../qml/LikesSync.js" as LikesSync

TestCase {
    name: "LikesSync"

    function test_a_favourite_on_an_unloaded_server_keeps_its_love() {
        // Liked only on the server copy, which hasn't loaded, so the local copy looks unliked.
        compare(LikesSync.allServerFavoritesFound(["jellyfin:home/item1"], [undefined]), false)
    }

    function test_unloves_once_every_favourite_is_found() {
        const serverCopy = { filePath: "jellyfin:home/item1", title: "Far", artist: "Bo" }
        compare(LikesSync.allServerFavoritesFound(["jellyfin:home/item1"], [serverCopy]), true)
    }

    function test_a_song_deleted_from_its_server_doesnt_stop_unloves() {
        // Missing from the server's complete list, with nothing remembered about it.
        compare(LikesSync.allServerFavoritesFound(["jellyfin:home/gone"], [undefined], path => path === "jellyfin:home/gone"), true)
        // A song that exists but isn't matched yet, as after restoring a backup, still holds unloves back.
        compare(LikesSync.allServerFavoritesFound(["jellyfin:home/item1"], [undefined], path => path === "jellyfin:home/gone"), false)
    }

    function test_a_missing_local_file_doesnt_stop_unloves() {
        compare(LikesSync.allServerFavoritesFound(["c:/music/gone.mp3"], [undefined]), true)
    }

    function test_a_server_song_out_of_reach_stands_in_by_its_remembered_title_and_artist() {
        const local = { filePath: "c:/music/far.mp3", title: "Far", artist: "Bo" }
        const remembered = path => path === "jellyfin:home/item1" ? { filePath: path, title: "Far", artist: "Bo" } : {}
        const songs = LikesSync.withRemembered([undefined, local, undefined],
                                               ["jellyfin:home/item1", "c:/music/far.mp3", "jellyfin:home/gone"],
                                               remembered)
        compare(songs[0].title, "Far")
        compare(songs[1], local)
        compare(songs[2], null)
        // The local copy of a hidden server song is unliked with it.
        const paths = LikesSync.withOtherLikedCopies(["jellyfin:home/item1"], [songs[0]], [local],
                                                     track => (track.title + "|" + track.artist).toLowerCase(),
                                                     () => true)
        compare(paths, ["jellyfin:home/item1", "c:/music/far.mp3"])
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
        // Untagged files get the placeholder artist, which says nothing about the song.
        const placeholder = { filePath: "c:/a/intro.mp3", title: "intro", artist: "Unknown Artist" }
        const sameName = { filePath: "c:/b/intro.mp3", title: "intro", artist: "Unknown Artist" }
        compare(LikesSync.withOtherLikedCopies([placeholder.filePath], [placeholder], [placeholder, sameName], keyOf,
                                               () => true),
                [placeholder.filePath])
    }

    function test_a_server_that_hasnt_loaded_is_left_alone() {
        const local = { filePath: "c:/music/far.mp3", title: "Far", artist: "Bo" }
        // The server's songs aren't in the list yet, so its copy keeps its like.
        compare(LikesSync.withOtherLikedCopies([local.filePath], [local], [local], keyOf, () => true), [local.filePath])
    }

    function sameKey(path) { return path.toLowerCase() }

    function test_a_server_list_older_than_an_unlike_doesnt_bring_the_like_back() {
        const unsent = LikesSync.withServerUnlike({}, "jellyfin:home/item1", true)
        const stale = [{ filePath: "jellyfin:home/item1", isFavorite: true }]
        const read = LikesSync.readServerLikes(stale, unsent, sameKey, () => false, true)
        compare(read.like.length, 0, "not liked again")
        compare(read.resend.map(track => track.filePath), ["jellyfin:home/item1"], "the unlike is sent again")
    }

    function test_an_unlike_kept_through_a_restart_or_a_failed_request_is_sent_when_the_server_answers() {
        // Saved as text, as the app keeps it between launches.
        const unsent = JSON.parse(JSON.stringify(LikesSync.withServerUnlike({}, "subsonic:home/7", true)))
        const listed = [{ filePath: "subsonic:home/7", isFavorite: true }]
        compare(LikesSync.readServerLikes(listed, unsent, sameKey, () => false, true).resend.length, 1)
        const taken = LikesSync.readServerLikes([{ filePath: "subsonic:home/7", isFavorite: false }], unsent, sameKey,
                                                () => false, true)
        compare(taken.taken, ["subsonic:home/7"], "forgotten once the server shows it taken")
    }

    function test_liking_again_drops_the_kept_unlike_and_a_server_like_comes_through() {
        const unsent = LikesSync.withServerUnlike(LikesSync.withServerUnlike({}, "jellyfin:home/item1", true),
                                                  "jellyfin:home/item1", false)
        compare(Object.keys(unsent).length, 0)
        const liked = [{ filePath: "jellyfin:home/item2", isFavorite: true }]
        compare(LikesSync.readServerLikes(liked, unsent, sameKey, () => false, true).like.length, 1,
                "a like made on the server is taken")
    }

    function test_a_list_from_the_cache_or_downloads_doesnt_answer_for_an_unlike() {
        // Liked here after the last list, then unliked while the server couldn't be told.
        const unsent = LikesSync.withServerUnlike({}, "jellyfin:home/item1", true)
        const cached = [{ filePath: "jellyfin:home/item1", isFavorite: false }]
        const read = LikesSync.readServerLikes(cached, unsent, sameKey, () => false, false)
        compare(read.taken.length, 0, "kept")
        compare(read.resend.length, 0, "not sent from an old list")
        compare(LikesSync.readServerLikes([{ filePath: "jellyfin:home/item1", isFavorite: true }], unsent, sameKey,
                                          () => false, false).like.length, 0, "an old like doesn't come back")
    }

    function test_a_song_liked_here_again_never_has_its_old_unlike_resent() {
        // A failed unlike, then a backup restore puts the favourite back without a like going through.
        const unsent = LikesSync.withServerUnlike({}, "jellyfin:home/item1", true)
        const listed = [{ filePath: "jellyfin:home/item1", isFavorite: true }]
        for (const fetched of [true, false]) {
            const read = LikesSync.readServerLikes(listed, unsent, sameKey, () => true, fetched)
            compare(read.resend.length, 0, "not sent again")
            compare(read.taken, ["jellyfin:home/item1"], "forgotten")
        }
    }

    function test_signing_in_or_out_drops_that_servers_kept_unlikes() {
        let unsent = LikesSync.withServerUnlike({}, "jellyfin:home/item1", true)
        unsent = LikesSync.withServerUnlike(unsent, "subsonic:home/7", true)
        compare(Object.keys(LikesSync.withoutProvider(unsent, "jellyfin")), ["subsonic:home/7"])
    }
}
