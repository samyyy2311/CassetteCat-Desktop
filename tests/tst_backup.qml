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

    function test_keeps_saved_equalizer_presets() {
        const preset = { name: "Car", bands: [1, 0, 0, 0, 0, 0, 0, 0, 0, -2.5], preamp: -1 }
        const data = Backup.read(JSON.stringify({ equalizerPresets: [preset, null, { name: "Short", bands: [1], preamp: 0 },
                                                                     { name: "", bands: preset.bands, preamp: 0 }] }))
        compare(data, { equalizerPresets: [preset] })
        verify(Backup.read(JSON.stringify({ closeToTray: true })).equalizerPresets === undefined)
    }

    function test_auto_backup_is_due_after_its_interval() {
        const day = 86400000
        const now = 100 * day
        verify(!Backup.autoBackupDue("off", 0, 0, now))
        verify(Backup.autoBackupDue("weekly", 0, 0, now), "the first one runs straight away")
        verify(!Backup.autoBackupDue("weekly", 0, now - 6 * day, now))
        verify(Backup.autoBackupDue("weekly", 0, now - 7 * day, now))
        verify(!Backup.autoBackupDue("daily", 0, now - day + 1, now))
        verify(Backup.autoBackupDue("monthly", 0, now - 30 * day, now))
        verify(!Backup.autoBackupDue("custom", 3, now - 2 * day, now))
        verify(Backup.autoBackupDue("custom", 3, now - 3 * day, now))
        verify(Backup.autoBackupDue("custom", "x", now - day, now), "a bad custom value means daily")
        verify(Backup.autoBackupDue("weekly", 0, now + day, now), "a clock set back doesn't stop backups")
    }

    function test_an_empty_library_isnt_backed_up_over_a_good_one() {
        verify(!Backup.hasLibraryState({ favoriteTracks: {}, playlists: [], playCounts: {} }))
        verify(!Backup.hasLibraryState({ accentName: "red" }))
        verify(Backup.hasLibraryState({ favoriteTracks: { "c:/a.mp3": true } }))
        verify(Backup.hasLibraryState({ playlists: [{ name: "Road" }] }))
    }

    function test_radio_stations_count_as_a_library() {
        verify(Backup.hasLibraryState({ radioFavorites: [{ streamUrl: "http://radio" }] }))
        verify(Backup.hasLibraryState({ radioCustomStations: [{ streamUrl: "http://radio" }] }))
    }

    function test_an_empty_library_only_fills_an_empty_folder() {
        const empty = { favoriteTracks: {} }
        verify(Backup.skipsEmptyBackup(empty, 0, true), "a reinstall doesn't replace the backup already there")
        verify(Backup.skipsEmptyBackup(empty, 5, false))
        verify(!Backup.skipsEmptyBackup(empty, 0, false), "a new user's first backup goes ahead")
        verify(!Backup.skipsEmptyBackup({ playlists: [{ name: "Road" }] }, 5, true))
    }

    function test_station_sign_ins_stay_out_of_backups() {
        const stations = [{ name: "Mine", streamUrl: "https://me:secret@radio.example/live?x=a@b", homepage: "http://radio.example" }]
        compare(Backup.withoutSignIn(stations), [{ name: "Mine", streamUrl: "https://radio.example/live?x=a@b", homepage: "http://radio.example" }])
        compare(stations[0].streamUrl, "https://me:secret@radio.example/live?x=a@b", "the station itself keeps its address")
        compare(Backup.withoutSignIn(undefined), [])
        compare(Backup.addressWithoutSignIn("https://me:p@ss@radio.example/live"), "https://radio.example/live",
                "a password holding an @ goes too")
        compare(Backup.addressWithoutSignIn("https://radio.example/live?sid=1&Token=x&api_key=y&PASSWORD=z#top"),
                "https://radio.example/live?sid=1#top", "sign-ins in the query go, and the rest stays")
        compare(Backup.addressWithoutSignIn("https://radio.example/live?token=x"), "https://radio.example/live")
        for (const name of ["client_secret", "access_token", "api-key", "user_password", "X-Amz-Credential", "sessionId", "auth_code", "key", "apiKey", "stream-key"])
            compare(Backup.addressWithoutSignIn("https://radio.example/live?" + name + "=x&bitrate=128"),
                    "https://radio.example/live?bitrate=128", name)
        for (const name of ["pw", "passphrase", "passcode", "authorization"])
            compare(Backup.addressWithoutSignIn("https://radio.example/live?" + name + "=x"), "https://radio.example/live", name)
        for (const query of ["sid=8f3kd02", "%73id=8f3kd02", "sid=12345", "sid=account=123", "sid"])
            compare(Backup.addressWithoutSignIn("https://radio.example/live?" + query), "https://radio.example/live", query)
        for (const query of ["sid=1", "sid=%31", "monkey=1", "mount=/live", "format=mp3", "station=keynote", "passage=2", "author=me"])
            compare(Backup.addressWithoutSignIn("https://radio.example/live?" + query), "https://radio.example/live?" + query)
        compare(Backup.keysWithoutSignIn({ "http://radio.example/a?token=1": 2, "http://radio.example/a?token=2": 4 }, Math.max),
                { "http://radio.example/a": 4 }, "keys cleaned the same way are combined")
    }

    function test_station_plays_and_likes_lose_their_sign_ins() {
        compare(Backup.keysWithoutSignIn({ "http://me:pw@radio.example/a": 5, "http://radio.example/a": 3, "c:/a.mp3": 1 }, Math.max),
                { "http://radio.example/a": 5, "c:/a.mp3": 1 })
        compare(Backup.playlistsWithoutSignIn([{ id: "a", trackPaths: ["http://me:pw@radio.example/a", "c:/a.mp3"] },
                                               { id: "b", rules: ["RECENTLY_ADDED"] }]),
                [{ id: "a", trackPaths: ["http://radio.example/a", "c:/a.mp3"] }, { id: "b", rules: ["RECENTLY_ADDED"] }])
    }

    function test_restoring_keeps_the_sign_in_of_a_station_here() {
        const here = [{ name: "Mine", streamUrl: "http://me:pw@radio.example/a" }]
        compare(Backup.keepingSignIns([{ name: "Mine (backup)", streamUrl: "http://radio.example/a" },
                                       { name: "New", streamUrl: "http://other.example" }], here),
                [{ name: "Mine (backup)", streamUrl: "http://me:pw@radio.example/a" }, { name: "New", streamUrl: "http://other.example" }])
    }

    function test_restoring_picks_the_right_sign_in_among_several() {
        const here = [{ id: "a", streamUrl: "http://radio.example/live?token=one" },
                      { id: "b", streamUrl: "http://radio.example/live?token=two" }]
        compare(Backup.keepingSignIns([{ id: "b", streamUrl: "http://radio.example/live" }], here),
                [{ id: "b", streamUrl: "http://radio.example/live?token=two" }], "the same station by id")
        compare(Backup.keepingSignIns([{ id: "c", streamUrl: "http://radio.example/live" }], here),
                [{ id: "c", streamUrl: "http://radio.example/live" }], "left as it is when it can't tell which")
        // Favourites and custom stations are passed together, so either can hold the sign-in.
        const both = [{ id: "f", streamUrl: "http://other.example/a" }, { id: "c", streamUrl: "http://me:pw@radio.example/b" }]
        compare(Backup.keepingSignIns([{ id: "f2", streamUrl: "http://radio.example/b" }], both),
                [{ id: "f2", streamUrl: "http://me:pw@radio.example/b" }], "the only one, from either list")
        const noIds = [{ id: "", streamUrl: "http://radio.example/c?token=one" }, { id: "", streamUrl: "http://radio.example/c?token=two" }]
        compare(Backup.keepingSignIns([{ id: "", streamUrl: "http://radio.example/c" }], noIds),
                [{ id: "", streamUrl: "http://radio.example/c" }], "an empty id tells nothing apart")
        compare(Backup.keepingSignIns([{ id: "z", streamUrl: "http://radio.example/B" }], both),
                [{ id: "z", streamUrl: "http://radio.example/B" }], "another station's address differs by case")
    }

    function test_restored_likes_plays_and_playlists_follow_the_signed_address() {
        const signed = Backup.signedAddressOf([{ streamUrl: "http://radio.example/a?Token=XY" },
                                               { streamUrl: "http://radio.example/b?token=1" },
                                               { streamUrl: "http://radio.example/b?token=2" }])
        const signedLike = Backup.signedAddressOf([{ streamUrl: "http://radio.example/A?Token=XY" }], address => address.toLowerCase())
        compare(Backup.rekeyed({ "http://radio.example/a": true, "c:/a.mp3": true }, signedLike, (a, b) => a || b),
                { "http://radio.example/a?token=xy": true, "c:/a.mp3": true }, "a like, kept lowercased")
        compare(signed("http://radio.example/A"), "http://radio.example/A", "another station's address differs by case")
        compare(Backup.rekeyed({ "http://radio.example/a": 2, "http://radio.example/a?Token=XY": 5 }, signed, Math.max),
                { "http://radio.example/a?Token=XY": 5 }, "a play count, combined with one already there")
        compare(Backup.playlistPaths([{ id: "p", trackPaths: ["http://radio.example/a", "http://radio.example/b"] }], signed),
                [{ id: "p", trackPaths: ["http://radio.example/a?Token=XY", "http://radio.example/b"] }],
                "a playlist entry, left as it is when several stations differ")
    }

    function test_combines_play_counts() {
        compare(Backup.combined({ a: 5, b: 1 }, { b: 3, c: 2, a: 4 }, Math.max), { a: 5, b: 3, c: 2 })
    }
}
