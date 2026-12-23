import QtQuick
import QtTest
import "../qml/QueueOrder.js" as QueueOrder

TestCase {
    name: "QueueOrder"

    function id(track) { return track }

    function test_played_songs_stay_when_shuffle_turns_off() {
        // Played E, B; H is playing.
        const queue = ["E", "B", "H", "D", "J", "A", "I"]
        const original = ["A", "B", "D", "E", "H", "I", "J"]
        compare(QueueOrder.unshuffled(queue, 2, original, id), ["E", "B", "H", "I", "J", "A", "D"])
    }

    function test_nothing_upcoming_is_dropped() {
        const queue = ["C", "A", "B"]
        compare(QueueOrder.unshuffled(queue, 0, ["A", "B", "C"], id), ["C", "A", "B"])
        compare(QueueOrder.unshuffled(queue, 2, ["A", "B", "C"], id), ["C", "A", "B"])
    }

    function test_songs_missing_from_the_original_go_last() {
        compare(QueueOrder.unshuffled(["A", "X", "C", "B"], 0, ["A", "B", "C"], id), ["A", "B", "C", "X"])
    }

    function test_play_next_lands_after_the_current_song() {
        compare(QueueOrder.withNext(["A", "B", "C", "D"], "B", ["D"], id), ["A", "B", "D", "C"])
        compare(QueueOrder.withNext(["A", "B"], "B", ["Z"], id), ["A", "B", "Z"])
        compare(QueueOrder.withNext(["A", "B"], "Q", ["Z"], id), ["Z", "A", "B"])
        compare(QueueOrder.withNext(["A", "B", "C", "D"], "B", ["D", "Z", "A"], id), ["B", "D", "Z", "A", "C"])
    }

    function test_songs_added_by_hand_go_ahead_of_autoplay_picks() {
        const picks = { C: true, D: true }
        compare(QueueOrder.withAtEnd(["A", "B", "C", "D"], "A", ["Z"], picks, id), ["A", "B", "Z", "C", "D"])
        compare(QueueOrder.withAtEnd(["A", "B", "C", "D"], "C", ["Z"], picks, id), ["A", "B", "C", "Z", "D"])
        compare(QueueOrder.withAtEnd(["A", "B", "C", "D"], "A", ["E"], {}, id), ["A", "B", "C", "D", "E"])
        compare(QueueOrder.withAtEnd(["A", "B", "C"], "B", ["A"], {}, id), ["B", "C", "A"])
    }

    function test_play_next_survives_turning_shuffle_off() {
        const original = QueueOrder.withNext(["A", "B", "C", "D"], "B", ["D"], id)
        // Shuffled on B, with D next.
        compare(QueueOrder.unshuffled(["A", "B", "D", "C"], 1, original, id), ["A", "B", "D", "C"])
    }

    function test_guest_songs_keep_their_turns() {
        const guest = track => ["G", "X", "Y", "Z"].includes(track)
        // The host moved Y before X; Z still lands after both.
        compare(QueueOrder.withGuestSong(["A", "B", "X", "Y"], ["A", "B", "Y", "X"], "Z", id, guest), ["A", "B", "X", "Y", "Z"])
        // Another guest's first song goes before a guest's second, as the queue put it.
        compare(QueueOrder.withGuestSong(["A", "X", "G"], ["A", "X"], "Y", id, guest), ["A", "X", "Y", "G"])
        compare(QueueOrder.withGuestSong(["A", "B"], ["A"], "Z", id, guest), ["A", "Z", "B"])
        compare(QueueOrder.withGuestSong(["A", "B"], [], "Z", id, guest), ["Z", "A", "B"])
        // X waits after A although it comes before A in the original order.
        const original = QueueOrder.withGuestSong(["H", "X", "A", "Y"], ["H", "A", "Y", "X"], "Z", id, guest, "A")
        compare(original, ["H", "X", "Z", "A", "Y"])
        compare(QueueOrder.unshuffled(["H", "A", "Y", "X", "Z"], 1, original, id), ["H", "A", "Y", "X", "Z"])
        compare(QueueOrder.withGuestSong(["H", "A", "B"], ["H", "A"], "Z", id, guest, "A"), ["H", "A", "Z", "B"])
    }
}
