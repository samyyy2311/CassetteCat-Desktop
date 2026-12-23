import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    property string accentName
    property string customAccentColor
    property int albumArtRadius: 16
    property string nowPlayingBackdrop: "tinted"
    property string seekBarStyle: "line"
    property bool floatingPlayerBar: false
    property string nowPlayingVisualizer: "off"
    property bool playerBarGlass: false
    property string playerBarBlur: "medium"
    property string appTheme: "black"
    property bool showRemainingTime: true
    property string appFont
    property var fontFamilies: []
    property int openedInterfaceSize: -1
    property string trackDensity: "comfortable"
    property bool showFormatBadges: true
    property var homeSections: []
    property var playerBarButtons: []
    readonly property var homeSectionNames: ({
        startHere: qsTr("Start here"),
        heavyRotation: qsTr("Heavy Rotation"),
        recentlyPlayed: qsTr("Recently Played"),
        recentlyAdded: qsTr("Recently Added"),
        forgottenFavorites: qsTr("Forgotten Favorites"),
        onThisDay: qsTr("On This Day"),
        albums: qsTr("Albums in Rotation"),
        artists: qsTr("Artists")
    })
    readonly property var playerBarButtonNames: ({
        phone: qsTr("Phone Remote"),
        speakers: qsTr("Play On"),
        lyrics: qsTr("Lyrics"),
        queue: qsTr("Queue"),
        miniPlayer: qsTr("Mini Player"),
        nowPlaying: qsTr("Now Playing Deck")
    })

    signal accentSelected(string value)
    signal customAccentSelected(string hexColor)
    signal albumArtRadiusSelected(int value)
    signal nowPlayingBackdropSelected(string value)
    signal seekBarStyleSelected(string value)
    signal floatingPlayerBarSelected(bool value)
    signal nowPlayingVisualizerSelected(string value)
    signal playerBarGlassSelected(bool value)
    signal playerBarBlurSelected(string value)
    signal appThemeSelected(string value)
    signal showRemainingTimeSelected(bool value)
    signal appFontSelected(string value)
    signal restartRequested()
    signal trackDensitySelected(string value)
    signal showFormatBadgesSelected(bool value)
    signal homeSectionsSelected(var value)
    signal playerBarButtonsSelected(var value)

    component ChoiceList: SettingCard {
        id: choiceList
        required property var choices
        required property var names
        required property string hint
        signal chosen(var value)

        function moved(index, step) {
            const list = choices.slice()
            const [item] = list.splice(index, 1)
            list.splice(index + step, 0, item)
            return list
        }

        Repeater {
            model: choiceList.choices

            ColumnLayout {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                spacing: 0

                SettingDivider { visible: index > 0 }

                SettingRow {
                    title: choiceList.names[modelData.id] || modelData.id
                    subtitle: index === 0 ? choiceList.hint : ""

                    RowLayout {
                        spacing: 6

                        SettingButton {
                            iconName: "chevron-up"
                            accessibleName: qsTr("Move %1 up").arg(choiceList.names[modelData.id])
                            enabled: index > 0
                            onClicked: choiceList.chosen(choiceList.moved(index, -1))
                        }

                        SettingButton {
                            iconName: "chevron-down"
                            accessibleName: qsTr("Move %1 down").arg(choiceList.names[modelData.id])
                            enabled: index < choiceList.choices.length - 1
                            onClicked: choiceList.chosen(choiceList.moved(index, 1))
                        }

                        SettingSwitch {
                            checked: modelData.shown
                            Accessible.name: qsTr("Show %1").arg(choiceList.names[modelData.id])
                            onToggled: val => {
                                const list = choiceList.choices.slice()
                                list[index] = { id: modelData.id, shown: val }
                                choiceList.chosen(list)
                            }
                        }
                    }
                }
            }
        }
    }

    Layout.fillWidth: true
    spacing: 16

    SectionLabel { text: qsTr("Color Scheme") }

    SettingCard {
        SettingRow {
            iconName: "moon"
            title: qsTr("Theme")
            subtitle: qsTr("System follows your computer's light and dark mode. Midnight is pitch black for dark rooms and OLED screens, Dark has grey cards")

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

    SectionLabel { text: qsTr("Interface Size") }

    SettingCard {
        SettingChoiceGroup {
            id: interfaceSize
            property int percent: appSettings.value("ui/scale", 0)
            iconName: "maximize-2"
            title: qsTr("Interface Size")
            subtitle: qsTr("How large text, covers and buttons are. Applies the next time you open CassetteCat")
            options: [{ value: 0, label: qsTr("Automatic") }].concat(
                [90, 100, 110, 125, 150].map(size => ({ value: size, label: size + "%" })))
            selectedValue: percent
            onOptionSelected: val => {
                percent = val
                appSettings.setValue("ui/scale", percent)
            }

            // Only Windows builds can start themselves again.
            SettingButton {
                visible: Qt.platform.os === "windows" && root.openedInterfaceSize >= 0 && interfaceSize.percent !== root.openedInterfaceSize
                text: qsTr("Restart Now")
                primary: true
                onClicked: root.restartRequested()
            }
        }
    }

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

        SettingChoiceGroup {
            iconName: "audio-lines"
            title: qsTr("Now Playing Visualizer")
            subtitle: qsTr("A shape under the cover that moves with the music")
            options: [
                { value: "off", label: qsTr("Off") },
                { value: "meter", label: qsTr("Tape Deck Meter") },
                { value: "dots", label: qsTr("Mirrored Dots") },
                { value: "lines", label: qsTr("Layered Lines") }
            ]
            selectedValue: root.nowPlayingVisualizer
            onOptionSelected: val => root.nowPlayingVisualizerSelected(String(val))
        }

        SettingDivider {}

        SettingRow {
            iconName: "fast-forward"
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

    SectionLabel {
        visible: root.playerBarButtons.length > 0
        text: qsTr("Player Bar")
    }

    ChoiceList {
        visible: root.playerBarButtons.length > 0
        choices: root.playerBarButtons
        names: root.playerBarButtonNames
        hint: qsTr("Choose which buttons the player bar shows, and their order")
        onChosen: value => root.playerBarButtonsSelected(value)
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

    SectionLabel {
        visible: root.homeSections.length > 0
        text: qsTr("Home")
    }

    ChoiceList {
        visible: root.homeSections.length > 0
        choices: root.homeSections
        names: root.homeSectionNames
        hint: qsTr("Choose which sections Home shows, and their order")
        onChosen: value => root.homeSectionsSelected(value)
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
