import QtQuick
import QtTest
import "../qml/ImportedPlaylists.js" as ImportedPlaylists

TestCase {
    name: "ImportedPlaylists"

    property int ids: 0
    function newId() { return "new" + (++ids) }

    function test_same_named_playlists_gain_songs_without_losing_any() {
        const mine = { id: "a", name: "Mix", trackPaths: ["s1", "s9"] }
        const smart = { id: "b", name: "Recent", rules: ["FAVORITES_ONLY"] }
        const imported = [
            { name: "Mix", trackPaths: ["s2", "s1"] },
            { name: "Mix", trackPaths: ["s3"] },
            { name: "Recent", trackPaths: ["s4"] },
            { name: "Empty", trackPaths: [] }
        ]
        const merged = ImportedPlaylists.withImported([mine, smart], imported, newId)
        compare(merged.map(playlist => playlist.name), ["Mix", "Recent", "Mix", "Recent"])
        compare(merged[0].trackPaths, ["s1", "s9", "s2"])
        compare(merged[1], smart)
        compare(merged[2].trackPaths, ["s3"])
        compare(merged[3].trackPaths, ["s4"])

        const again = ImportedPlaylists.withImported(merged, imported, newId)
        compare(again.map(playlist => playlist.id), merged.map(playlist => playlist.id))
        compare(again.map(playlist => playlist.trackPaths), merged.map(playlist => playlist.trackPaths))
    }

    function test_a_name_in_other_case_matches_and_keeps_repeated_songs() {
        const mine = { id: "a", name: "Mix", trackPaths: ["s1", "s1", "s2"] }
        const merged = ImportedPlaylists.withImported([mine], [{ name: "mix", trackPaths: ["s3", "s1"] }], newId)
        compare(merged.length, 1)
        compare(merged[0].trackPaths, ["s1", "s1", "s2", "s3"])
    }
}
