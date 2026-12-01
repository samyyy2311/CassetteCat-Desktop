import QtQuick
import QtTest
import "../qml/Milestones.js" as Milestones

TestCase {
    name: "Milestones"

    function test_tiers_by_step() {
        compare(Milestones.tier(100).name, "bronze")
        compare(Milestones.tier(250).name, "bronze")
        compare(Milestones.tier(500).name, "silver")
        compare(Milestones.tier(1000).name, "silver")
        compare(Milestones.tier(2500).name, "gold")
        compare(Milestones.tier(10000).name, "platinum")
        compare(Milestones.tier(50000).name, "diamond")
        compare(Milestones.tier(100).color, "#B27A4E")
    }

    function test_next_step() {
        compare(Milestones.next(0), 100)
        compare(Milestones.next(100), 500)
        compare(Milestones.next(100000), 0)
    }

    function test_artist_shelf_keeps_each_artists_highest() {
        const shelf = Milestones.artistShelf([
            { kind: "plays", threshold: 100, at: 1, artist: "Ann" },
            { kind: "plays", threshold: 250, at: 2, artist: "Ann" },
            { kind: "plays", threshold: 100, at: 3, artist: "Bo" },
            { kind: "minutes", threshold: 500, at: 4 }
        ])
        compare(shelf.length, 2)
        compare(shelf[0].artist, "Ann")
        compare(shelf[0].threshold, 250)
    }

    function test_artist_named_like_an_object_key() {
        const shelf = Milestones.artistShelf([{ kind: "plays", threshold: 100, at: 1, artist: "Constructor" }])
        compare(shelf.length, 1)
        compare(shelf[0].artist, "Constructor")
    }

    function test_best_puts_the_ladder_first() {
        const best = Milestones.best([
            { kind: "plays", threshold: 1000, at: 1, artist: "Ann" },
            { kind: "minutes", threshold: 500, at: 2 }
        ])
        compare(best.kind, "minutes")
    }
}
