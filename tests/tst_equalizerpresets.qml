import QtQuick
import QtTest
import "../qml"

Item {
    id: scene
    width: 900
    height: 900

    property color textPrimary: "white"
    property color textSecondary: "silver"
    property color silverDim: "gray"
    property color surfaceCard: "#181818"
    property color surfaceInput: "#202020"
    property color surfaceElevated: "#282828"
    property color borderSubtle: "#333333"
    property color recordRed: "#e5383b"
    property color recordRedHover: "#ff4d4f"
    property color danger: "#ff5555"
    property color capTop: "#2a2a2a"
    property color capBottom: "#141414"
    property color accentText: "#e5383b"
    property string displayFont: "Arial"
    property string bodyFont: "Arial"
    property string monoFont: "Courier New"

    QtObject {
        id: speakers
        property string activeId: ""
    }

    QtObject {
        id: player
        property var equalizer: ({ enabled: true, mode: "simple", preset: "Custom", preamp: -3,
                                   bands: [3, 2, 1, 0, 0, 0, 0, 0, 0, 0] })
        property var equalizerPresets: []
        property bool equalizerPerOutput: false
        function setEqualizer(settings) { equalizer = settings }
    }

    SettingsEqualizerCard {
        id: card
        width: 860
    }

    TestCase {
        name: "EqualizerPresets"
        when: windowShown

        function init() {
            player.equalizerPresets = []
            card.apply({ preset: "Custom", preamp: -3, bands: [3, 2, 1, 0, 0, 0, 0, 0, 0, 0] })
        }

        function test_saving_keeps_the_sliders_and_preamp() {
            card.savePreset("Car")
            compare(player.equalizer.preset, "Car")
            compare(player.equalizerPresets.length, 1)
            compare(player.equalizerPresets[0].bands[0], 3)
            compare(player.equalizerPresets[0].preamp, -3)
            verify(card.ownPresetChosen)
        }

        function test_saving_the_same_name_replaces_it() {
            card.savePreset("Car")
            card.setBand(0, 6)
            card.savePreset("car")
            compare(player.equalizerPresets.length, 1)
            compare(player.equalizerPresets[0].name, "car")
            compare(player.equalizerPresets[0].bands[0], 6)
        }

        function test_renaming_keeps_the_sound() {
            card.savePreset("Car")
            card.savePreset("Home")
            card.renamePreset("Home", "Living room")
            compare(player.equalizerPresets.map(p => p.name), ["Car", "Living room"])
            compare(player.equalizer.preset, "Living room")
            compare(player.equalizerPresets[1].bands[0], 3)
        }

        function test_deleting_leaves_the_sliders() {
            card.savePreset("Car")
            card.deletePreset("Car")
            compare(player.equalizerPresets.length, 0)
            compare(player.equalizer.preset, "Custom")
            compare(player.equalizer.bands[0], 3)
        }

        function test_built_in_names_are_taken() {
            verify(card.isBuiltInName("flat"))
            verify(card.isBuiltInName("Custom"))
            verify(!card.isBuiltInName("Car"))
        }
    }
}
