import QtQuick
import QtTest
import "../qml/Backup.js" as Backup

TestCase {
    name: "Backup"

    function test_rejects_what_is_not_a_backup() {
        for (const text of ["", "{", "null", "[]", "3", "{\"name\":\"other\"}", "{\"playlists\":4}"])
            compare(Backup.read(text), null)
    }

    function test_keeps_good_fields_and_drops_damaged_ones() {
        const playlist = { id: "a", name: "Mix", trackPaths: ["s1"] }
        const smart = { id: "b", name: "New", rules: ["RECENTLY_ADDED"] }
        const data = Backup.read(JSON.stringify({
            version: 2, trackDensity: "compact", defaultLaunchPage: "nowhere", maxVolumePercent: 900, crossfadeSeconds: "5",
            closeToTray: false, customAccentColor: { toString: null }, downloadRules: { liked: true, recent: { toString: null } }, unknown: true, favoriteTracks: { a: true, b: false },
            inAppShortcutBindings: { playPause: { toString: null }, next: "" },
            playlists: [null, playlist, { id: "c", name: "No songs" }, { id: "d", name: "Odd", trackPaths: [1, "s2"] }, smart,
                        { id: {}, name: "Odd id", trackPaths: ["s1"] }, { id: "e", name: "Odd rule", rules: [{ toString: null }] },
                        { id: "f", name: "Odd songs", rules: [], trackPaths: "s1" }],
            radioFavorites: [null, { name: "No link" }, { streamUrl: "http://radio" }]
        }))
        compare(data, { trackDensity: "compact", closeToTray: false, downloadRules: { liked: true }, favoriteTracks: { a: true }, inAppShortcutBindings: { next: "" },
                        playlists: [playlist, { id: "d", name: "Odd", trackPaths: ["s2"] }, smart],
                        radioFavorites: [{ streamUrl: "http://radio" }] })
    }

    function test_combines_play_counts() {
        compare(Backup.combined({ a: 5, b: 1 }, { b: 3, c: 2, a: 4 }, Math.max), { a: 5, b: 3, c: 2 })
    }
}
