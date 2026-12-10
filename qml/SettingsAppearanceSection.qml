import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property string accentName
    property string customAccentColor
    property int albumArtRadius: 16
    property string nowPlayingBackdrop: "tinted"
    property string seekBarStyle: "line"
    property bool floatingPlayerBar: false
    property bool playerBarGlass: false
    property string playerBarBlur: "medium"
    property string appTheme: "black"
    property bool showRemainingTime: true
    property string appFont
    property var fontFamilies: []
    property string trackDensity: "comfortable"
    property bool showFormatBadges: true
    property var homeSections: []
    readonly property var homeSectionNames: ({
        startHere: qsTr("Start here"),
        heavyRotation: qsTr("Heavy Rotation"),
        recentlyPlayed: qsTr("Recently Played"),
        recentlyAdded: qsTr("Recently Added"),
        forgottenFavorites: qsTr("Forgotten Favorites"),
        albums: qsTr("Albums in Rotation"),
        artists: qsTr("Artists")
    })

    signal accentSelected(string value)
    signal customAccentSelected(string hexColor)
    signal albumArtRadiusSelected(int value)
    signal nowPlayingBackdropSelected(string value)
    signal seekBarStyleSelected(string value)
    signal floatingPlayerBarSelected(bool value)
    signal playerBarGlassSelected(bool value)
    signal playerBarBlurSelected(string value)
    signal appThemeSelected(string value)
    signal showRemainingTimeSelected(bool value)
    signal appFontSelected(string value)
    signal trackDensitySelected(string value)
    signal showFormatBadgesSelected(bool value)
    signal homeSectionsSelected(var value)

    function movedHomeSection(index, step) {
        const list = root.homeSections.slice()
        const [moved] = list.splice(index, 1)
        list.splice(index + step, 0, moved)
        return list
    }

    Layout.fillWidth: true
    spacing: 16

    SectionLabel { text: qsTr("Font") }

    SettingCard {
        SettingChoiceGroup {
            iconName: "type"
            title: qsTr("App Font")
            subtitle: qsTr("Any font installed on this computer, for all of CassetteCat's text")
            forceMenu: true
            options: [{ value: "", label: qsTr("Default") }].concat(
                root.fontFamilies.map(family => ({ value: family, label: family, font: family })))
            selectedValue: root.appFont
            onOptionSelected: val => root.appFontSelected(String(val))
        }
    }

    SectionLabel { text: qsTr("Color Scheme") }

    SettingCard {
        SettingRow {
            iconName: "moon"
            title: qsTr("Theme")
            subtitle: qsTr("System follows your computer's light and dark mode. Midnight is pitch black for dark rooms and OLED screens, Dark has warm grey cards")

            SettingSegmentedControl {
                Accessible.name: qsTr("Theme")
                options: [
                    { value: "system", label: qsTr("System") },
                    { value: "black", label: qsTr("Midnight") },
                    { value: "dark", label: qsTr("Dark") },
                    { value: "light", label: qsTr("Light") }
                ]
                selectedValue: root.appTheme
                onOptionSelected: val => root.appThemeSelected(val)
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "palette"
            title: qsTr("Accent Colour")
            subtitle: qsTr("Applied to active navigation, selected controls, playback, seek bars, and volume")
        }

        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 8
            spacing: 14

            Repeater {
                model: accentPresets
                delegate: ColorSwatch {
                    required property var modelData
                    color: modelData.base
                    label: modelData.label
                    selected: root.accentName === modelData.id
                    icon: selected ? "check" : ""
                    onClicked: root.accentSelected(modelData.id)
                }
            }

            ColorSwatch {
                color: selected ? root.customAccentColor : surfaceElevated
                label: qsTr("Custom")
                selected: root.accentName === "custom"
                icon: selected ? "check" : "sliders-horizontal"
                onClicked: colorPicker.open()
            }
        }

    }

    SectionLabel { text: qsTr("Cover Art & Backdrop") }

    SettingCard {
        SettingRow {
            iconName: "square"
            title: qsTr("Album Art Corners")
            subtitle: qsTr("Corner roundness for artwork thumbnails and cards")

            SettingSegmentedControl {
                options: [
                    { value: 0, label: qsTr("Square") },
                    { value: 8, label: qsTr("Soft") },
                    { value: 16, label: qsTr("Rounded") }
                ]
                selectedValue: root.albumArtRadius
                onOptionSelected: val => root.albumArtRadiusSelected(Number(val))
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "image"
            title: qsTr("Now Playing Backdrop")
            subtitle: qsTr("Moving slowly shifts the cover's colors, and uses more graphics memory")

            SettingSegmentedControl {
                options: [
                    { value: "tinted", label: qsTr("Tinted") },
                    { value: "moving", label: qsTr("Moving") },
                    { value: "clean", label: qsTr("Clean") }
                ]
                selectedValue: root.nowPlayingBackdrop
                onOptionSelected: val => root.nowPlayingBackdropSelected(val)
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "audio-lines"
            title: qsTr("Seek Bar")
            subtitle: qsTr("Waveform shows the song's loud and quiet parts, for songs on this computer; others show a line")

            SettingSegmentedControl {
                options: [
                    { value: "line", label: qsTr("Line") },
                    { value: "fader", label: qsTr("Fader") },
                    { value: "wavy", label: qsTr("Wavy") },
                    { value: "waveform", label: qsTr("Waveform") }
                ]
                selectedValue: root.seekBarStyle
                onOptionSelected: val => root.seekBarStyleSelected(val)
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "music"
            title: qsTr("Floating Player Bar")
            subtitle: qsTr("The player bar floats over the bottom of the page, with the page showing around it")

            SettingSwitch {
                checked: root.floatingPlayerBar
                onToggled: val => root.floatingPlayerBarSelected(val)
            }
        }

        SettingDivider {
            visible: root.floatingPlayerBar
        }

        SettingRow {
            visible: root.floatingPlayerBar
            iconName: "blend"
            title: qsTr("Glass Player Bar")
            subtitle: qsTr("The floating bar shows the page behind it, blurred")

            SettingSwitch {
                checked: root.playerBarGlass
                onToggled: val => root.playerBarGlassSelected(val)
            }
        }

        SettingDivider {
            visible: root.floatingPlayerBar && root.playerBarGlass
        }

        SettingRow {
            visible: root.floatingPlayerBar && root.playerBarGlass
            iconName: "eye"
            title: qsTr("Blur Strength")
            subtitle: qsTr("How much of the page shows through the bar")

            SettingSegmentedControl {
                Accessible.name: qsTr("Blur Strength")
                options: [
                    { value: "clear", label: qsTr("Clear") },
                    { value: "light", label: qsTr("Light") },
                    { value: "medium", label: qsTr("Medium") },
                    { value: "strong", label: qsTr("Strong") }
                ]
                selectedValue: root.playerBarBlur
                onOptionSelected: val => root.playerBarBlurSelected(val)
            }
        }
    }

    SectionLabel { text: qsTr("Track Lists") }

    SettingCard {
        SettingRow {
            iconName: "list"
            title: qsTr("Track Row Density")
            subtitle: qsTr("Vertical spacing for song rows in track lists")

            SettingSegmentedControl {
                options: [
                    { value: "comfortable", label: qsTr("Comfortable") },
                    { value: "compact", label: qsTr("Compact") }
                ]
                selectedValue: root.trackDensity
                onOptionSelected: val => root.trackDensitySelected(String(val))
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "file-audio"
            title: qsTr("Audio Format Badges")
            subtitle: qsTr("Show FLAC, MP3, and AAC badges on track rows and in Now Playing")

            SettingSwitch {
                checked: root.showFormatBadges
                onToggled: val => root.showFormatBadgesSelected(val)
            }
        }
    }

    // The setup sheet doesn't arrange Home, so it shows neither.
    SectionLabel {
        visible: root.homeSections.length > 0
        text: qsTr("Home")
    }

    SettingCard {
        visible: root.homeSections.length > 0

        Repeater {
            model: root.homeSections

            ColumnLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                spacing: 0

                SettingDivider { visible: index > 0 }

                SettingRow {
                    title: root.homeSectionNames[modelData.id] || modelData.id
                    subtitle: index === 0 ? qsTr("Choose which sections Home shows, and their order") : ""

                    RowLayout {
                        spacing: 6

                        SettingButton {
                            iconName: "chevron-up"
                            accessibleName: qsTr("Move %1 up").arg(root.homeSectionNames[modelData.id])
                            enabled: index > 0
                            onClicked: root.homeSectionsSelected(root.movedHomeSection(index, -1))
                        }

                        SettingButton {
                            iconName: "chevron-down"
                            accessibleName: qsTr("Move %1 down").arg(root.homeSectionNames[modelData.id])
                            enabled: index < root.homeSections.length - 1
                            onClicked: root.homeSectionsSelected(root.movedHomeSection(index, 1))
                        }

                        SettingSwitch {
                            checked: modelData.shown
                            Accessible.name: qsTr("Show %1").arg(root.homeSectionNames[modelData.id])
                            onToggled: val => {
                                const list = root.homeSections.slice()
                                list[index] = { id: modelData.id, shown: val }
                                root.homeSectionsSelected(list)
                            }
                        }
                    }
                }
            }
        }
    }

    SectionLabel { text: qsTr("Time Counter") }

    SettingCard {
        SettingRow {
            iconName: "clock"
            title: qsTr("Time Display")
            subtitle: qsTr("Show remaining time countdown or total track duration")

            SettingSegmentedControl {
                options: [
                    { value: true, label: qsTr("Remaining") },
                    { value: false, label: qsTr("Total") }
                ]
                selectedValue: root.showRemainingTime
                onOptionSelected: val => root.showRemainingTimeSelected(Boolean(val))
            }
        }
    }

    SettingColorPicker {
        id: colorPicker
        currentColor: root.customAccentColor
        onColorApplied: hex => {
            root.customAccentColor = hex
            root.customAccentSelected(hex)
            root.accentSelected("custom")
        }
    }
}
