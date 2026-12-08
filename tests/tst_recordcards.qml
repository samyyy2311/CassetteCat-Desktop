import QtQuick
import QtTest
import "../qml/RecordCards.js" as RecordCards

TestCase {
    name: "RecordCards"

    function song(index) {
        return { title: "Song " + index, artist: "Artist " + (index % 3), album: "Album " + index, genre: index % 2 ? "Jazz" : "Rock",
                 filePath: "C:/Music/" + index + ".flac" }
    }

    function year(withMonths) {
        const songs = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9].map(i => ({ track: song(i), plays: 50 - i, listenedMs: (50 - i) * 200000 }))
        return {
            plays: 455,
            listenedMs: 91000000,
            daysListened: 120,
            longestStreak: 4,
            topSongs: songs,
            topArtists: [0, 1, 2].map(i => ({ name: "Artist " + i, track: song(i), plays: 150 - i, listenedMs: 30000000 - i })),
            topAlbums: songs.map((row, i) => ({ name: "Album " + i, track: row.track, plays: row.plays, listenedMs: row.listenedMs })),
            topGenres: [{ name: "Rock", listenedMs: 50000000 }, { name: "Jazz", listenedMs: 40000000 }, { name: "Folk", listenedMs: 1000000 }],
            hourlyMs: Array.from({ length: 24 }, (_, hour) => hour === 21 ? 9000000 : 100000),
            months: withMonths ? Array.from({ length: 12 }, (_, month) => month === 3 ? 20000000 : 5000000) : [],
            monthTopSongs: withMonths ? Array.from({ length: 12 }, (_, month) => ({ track: song(month % 10) })) : [],
            newArtists: [{ name: "Artist 2", track: song(2) }],
            busiestDay: { at: new Date(2026, 3, 9).getTime(), ms: 7200000, track: song(4) },
            longestRun: { from: new Date(2026, 3, 1).getTime(), to: new Date(2026, 3, 4).getTime(), track: song(5) }
        }
    }

    function test_a_year_has_every_card_in_order_each_in_its_own_colour() {
        const cards = RecordCards.overview("Cassette Rewind 2026", year(true))
        compare(cards.map(card => card.body.kind === "spotlight" ? card.body.covers || "artist" : card.body.kind),
                ["total", "artist", "fan", "mosaic", "facts", "meters", "meters", "names", "summary"])
        compare(cards.map(card => card.tone), [0, 1, 2, 3, 4, 5, 6, 7, 8])
        compare(cards[5].body.counter.headline, Qt.locale().standaloneMonthName(3, Locale.LongFormat))
        verify(cards.every(card => card.label === "Cassette Rewind 2026"))
    }

    // The busiest month plays its own song on repeat, and the summary ends on the top song.
    function test_other_cards_each_play_a_song_not_heard_yet() {
        const songs = RecordCards.overview("", year(true)).map(card => RecordCards.songKey(card.song))
        const top = songs[2]
        const others = songs.filter((key, index) => index !== 2 && index !== 5 && index !== 8)
        compare(new Set(others.concat([top])).size, others.length + 1)
        compare(songs[8], top)
    }

    function test_a_top_song_heard_only_on_the_phone_leaves_its_cards_the_next_song() {
        const record = year(true)
        record.topSongs[0].track.filePath = ""
        const cards = RecordCards.overview("", record)
        compare(cards[2].body.name, "Song 0")
        compare(cards[2].song.title, "Song 1")
        compare(cards[8].song.title, "Song 1")
        verify(cards.every(card => card.song.filePath))
    }

    function test_the_artist_card_plays_a_song_credited_to_the_artist() {
        const record = year(true)
        record.topSongs[3].track.artist = "Artist 0 Tribute Band"
        record.topSongs[6].track.artist = "Artist 5 feat. Artist 0"
        compare(RecordCards.overview("", record)[1].song.title, "Song 6")
    }

    function test_a_month_has_no_busiest_month_card() {
        const record = year(true)
        record.month = 3
        const kinds = RecordCards.overview("", record).map(card => card.body.kind)
        compare(kinds.filter(kind => kind === "meters").length, 1)
    }

    function test_lists_from_cpp_need_not_be_arrays() {
        const record = year(false)
        record.topSongs = { length: 1, 0: record.topSongs[0] }
        compare(RecordCards.overview("", record)[2].body.name, "Song 0")
    }

    function test_a_card_names_its_period() {
        compare(RecordCards.label({ year: 2026, month: -1 }), "Cassette Rewind ’26")
        compare(RecordCards.label({ year: 2005, month: -1 }), "Cassette Rewind ’05")
        compare(RecordCards.label({ days: "3 – 9 Apr" }), "3 – 9 Apr")
        compare(RecordCards.label({}), "All time")
    }

    function test_a_card_is_described_for_screen_readers() {
        const cards = RecordCards.overview("Cassette Rewind ’26", year(true))
        compare(RecordCards.spoken(cards[2]), "Cassette Rewind ’26, The song you couldn't skip: Song 0")
        compare(RecordCards.spoken(cards[7]), "Cassette Rewind ’26, Your genres, ranked, Rock, Jazz, Folk")
    }

    function test_genres_are_ranked_by_the_minutes_they_show() {
        const record = year(true)
        record.topGenres = [{ name: "Rock", plays: 9, listenedMs: 1000000 }, { name: "Jazz", plays: 5, listenedMs: 50000000 },
                            { name: "Folk", plays: 3, listenedMs: 40000000 }]
        compare(RecordCards.spoken(RecordCards.overview("Cassette Rewind ’26", record)[7]),
                "Cassette Rewind ’26, Your genres, ranked, Jazz, Folk, Rock")
    }

    function test_a_list_says_whether_it_is_ranked_by_plays_or_minutes() {
        const rows = [{ name: "Artist 0", track: song(0), plays: 3, ms: 600000 }]
        const byPlays = RecordCards.spoken(RecordCards.list("", "artists", rows, { plays: 3, listenedMs: 600000 }, false))
        const byMinutes = RecordCards.spoken(RecordCards.list("", "artists", rows, { plays: 3, listenedMs: 600000 }, true))
        verify(byPlays !== byMinutes)
    }

    function test_the_first_card_names_its_period_and_runs_its_covers_and_faces() {
        const first = RecordCards.overview("", year(true), { year: 2026, month: -1 })[0]
        compare(first.body.counter.unit, "minutes in 2026")
        compare(first.body.covers.length, 8)
        compare(first.body.faces.map(face => face.artist), ["Artist 0", "Artist 1", "Artist 2"])
        compare(RecordCards.overview("", year(true), { days: true })[0].body.counter.unit, "minutes of music")
    }

    function test_the_minutes_line_picks_a_measure_that_suits_them() {
        compare(RecordCards.minutesLine(90), qsTr("About %n album(s), start to finish", "", 2))
        compare(RecordCards.minutesLine(2999), qsTr("Enough for %n ten-hour flight(s)", "", 4))
        compare(RecordCards.minutesLine(262800), qsTr("%1% of a whole year, all music").arg("50"))
        compare(RecordCards.minutesLine(30), "")
        compare(RecordCards.minutesLine(10000), qsTr("More than %n forty-hour week(s) of music", "", 4))
        const now = new Date(2026, 0, 10)
        compare(RecordCards.sinceLine(3000, new Date(2026, 0, 1, 20).getTime(), now),
                qsTr("About %n hour(s) a day since %1", "", 5).arg(Qt.locale().standaloneMonthName(0, Locale.LongFormat) + " 2026"))
        // Two calendar days, though where the clocks go forward they're 47 hours apart.
        compare(RecordCards.sinceLine(120, new Date(2026, 2, 8).getTime(), new Date(2026, 2, 9)),
                qsTr("About %n hour(s) a day since %1", "", 1).arg(Qt.locale().standaloneMonthName(2, Locale.LongFormat) + " 2026"))
    }

    function test_a_record_starts_at_its_first_month_of_totals_or_listens() {
        compare(RecordCards.recordStart({ firstListen: 0, monthsByYear: { "2025": [3, 7], "2026": [0] } }),
                new Date(2025, 3, 1).getTime())
        const listen = new Date(2025, 1, 14).getTime()
        compare(RecordCards.recordStart({ firstListen: listen, monthsByYear: { "2025": [1, 3] } }), listen)
        compare(RecordCards.recordStart({ firstListen: listen, monthsByYear: { "2024": [11], "2025": [1] } }),
                new Date(2024, 11, 1).getTime())
        compare(RecordCards.recordStart({ firstListen: listen }), listen)
    }

    function test_seconds_of_listening_read_as_under_a_minute() {
        const record = year(false)
        record.listenedMs = 30000
        const cards = RecordCards.overview("", record)
        compare(cards[0].body.counter.headline, "Under a minute")
        compare(cards[cards.length - 1].body.counter.headline, "Under a minute")
    }

    function test_the_whole_records_busiest_month_names_its_year() {
        const record = year(true)
        record.monthsYear = 2025
        const counter = RecordCards.overview("", record)[5].body.counter
        compare(counter.headline, Qt.locale().standaloneMonthName(3, Locale.LongFormat))
        compare(counter.unit, "your busiest month of 2025")
    }

    function test_a_blur_keeps_the_edges_and_softens_the_middle() {
        const pixels = new Array(4 * 9).fill(0)
        pixels[4 * 4] = 250
        RecordCards.blurPixels(pixels, 3, 3)
        verify(pixels[4 * 4] < 250 && pixels[0] > 0)
        compare(pixels[3], 255)
    }

    function pixels(colours) {
        return colours.reduce((all, colour) => all.concat(colour), [])
    }

    function test_a_card_takes_the_hue_of_its_most_colourful_art() {
        const tone = RecordCards.artTone(pixels([[30, 30, 30, 255], [40, 90, 200, 255], [200, 200, 200, 255], [0, 0, 0, 0]]))
        verify(!tone.mono)
        fuzzyCompare(tone.hue, 221.25 / 360, 0.002)
        verify(tone.saturation >= 0.45 && tone.saturation <= 0.8)
    }

    function test_grey_or_empty_art_gives_no_colour() {
        verify(RecordCards.artTone(pixels([[30, 30, 30, 255], [120, 118, 121, 255]])).mono)
        verify(RecordCards.artTone([]).mono)
    }
}
