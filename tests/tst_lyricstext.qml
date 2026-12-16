import QtQuick
import QtTest
import "../qml/LyricsText.js" as LyricsText

TestCase {
    name: "LyricsText"

    function test_timestamps_round_to_hundredths() {
        compare(LyricsText.lrcTimestamp(0), "[00:00.00]")
        compare(LyricsText.lrcTimestamp(61234), "[01:01.23]")
        compare(LyricsText.lrcTimestamp(59996), "[01:00.00]")
    }

    function test_tapped_lines_become_lrc() {
        const lines = [{ text: "First" }, { text: "Second" }]
        compare(LyricsText.toLrc(lines, [1500, 4250]), "[00:01.50]First\n[00:04.25]Second")
    }

    function test_a_repeated_line_shows_at_each_of_its_times() {
        const lines = LyricsText.parseLrc("[ar:Ann]\nWritten by Ann\n[00:12.00][00:45.00]Chorus\n[00:20:50]Verse", 0)
        compare(lines.map(line => line.timeMs), [12000, 20500, 45000])
        compare(lines[2].text, "Chorus")
    }

    function test_a_time_without_text_ends_the_line_before() {
        const lines = LyricsText.parseLrc("[00:10.00]A\n[00:14.00]\n[00:15.00]\n[00:30.00]B", 0)
        compare(lines.map(line => line.text), ["A", "B"])
        compare(lines[0].restMs, 14000)
        compare(lines[1].restMs, undefined)
    }

    function test_lines_can_end_in_a_lone_carriage_return() {
        compare(LyricsText.parseLrc("[00:10.00]A\r[00:20.00]B\r\n[00:30.00]C", 0).map(line => line.text), ["A", "B", "C"])
    }

    function test_a_files_offset_brings_lyrics_forward() {
        compare(LyricsText.parseLrc("[offset:+500]\n[00:10.00]A", 100)[0].timeMs, 9600)
    }

    function test_lyrics_without_times_stay_plain() {
        compare(LyricsText.parseLrc("First\n\nSecond").map(line => line.timeMs + line.text), ["-1First", "-1Second"])
    }

    function test_a_closing_word_time_ends_the_last_word() {
        const timed = LyricsText.timedWords("<00:12.30>Hello <00:12.80>world<00:13.50>", 0)
        compare(timed.text, "Hello world")
        compare(timed.endMs, 13500)
        const words = LyricsText.wordTimings({ timeMs: 12300, words: timed.words, wordsEndMs: timed.endMs }, 20000)
        compare(words[0].endMs, 12800)
        compare(words[1].endMs, 13500)
        compare(LyricsText.timedWords("<00:12.30>Hello <00:12.80>world", 0).endMs, -1)
    }
}
