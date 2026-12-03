import QtQuick
import QtTest
import "../qml/RecordCards.js" as RecordCards

TestCase {
    name: "RecordCards"

    function song(index) {
        return { title: "Song " + index, artist: "Artist " + (index % 3), album: "Album " + index, genre: index % 2 ? "Jazz" : "Rock" }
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

    function test_a_month_has_no_busiest_month_card() {
        const kinds = RecordCards.overview("", year(false)).map(card => card.body.kind)
        compare(kinds.filter(kind => kind === "meters").length, 1)
    }

    function test_lists_from_cpp_need_not_be_arrays() {
        const record = year(false)
        record.topSongs = { length: 1, 0: record.topSongs[0] }
        compare(RecordCards.overview("", record)[2].body.name, "Song 0")
    }

    function test_a_card_names_its_period() {
        compare(RecordCards.label({ year: 2026, month: -1 }), "Cassette Rewind 2026")
        compare(RecordCards.label({ days: "3 – 9 Apr" }), "3 – 9 Apr")
        compare(RecordCards.label({}), "All time")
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

    function test_only_files_here_are_played() {
        compare(RecordCards.songUrl("C:\\Music\\a.flac"), "file:///C:/Music/a.flac")
        compare(RecordCards.songUrl("/home/me/a.flac"), "file:///home/me/a.flac")
        compare(RecordCards.songUrl("subsonic:12"), "")
        compare(RecordCards.songUrl("https://example.org/a.mp3"), "")
        compare(RecordCards.songUrl(""), "")
    }
}
