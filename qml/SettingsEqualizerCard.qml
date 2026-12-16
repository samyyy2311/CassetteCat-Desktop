import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Shapes
import "AutoEqProfiles.js" as AutoEq

SettingCard {
    id: root

    readonly property var eq: player.equalizer
    readonly property var bandLabels: ["31", "62", "125", "250", "500", "1K", "2K", "4K", "8K", "16K"]
    readonly property var presets: [
        { name: "Flat", label: qsTr("Flat"), bands: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0] },
        { name: "Bass Boost", label: qsTr("Bass Boost"), bands: [6, 5, 4, 2, 0, 0, 0, 0, 0, 0] },
        { name: "Treble Boost", label: qsTr("Treble Boost"), bands: [0, 0, 0, 0, 0, 0, 1, 3, 5, 6] },
        { name: "Vocal", label: qsTr("Vocal"), bands: [-2, -2, -1, 0, 2, 3, 3, 2, 0, -1] },
        { name: "Loudness", label: qsTr("Loudness"), bands: [4, 3, 1, 0, -1, -1, 0, 1, 3, 4] }
    ]
    readonly property bool advanced: eq.mode === "advanced"
    readonly property var advancedFilters: eq.advanced ? eq.advanced.filters : []
    readonly property real advancedPreamp: eq.advanced ? eq.advanced.preamp : 0
    readonly property var curve: advanced ? player.equalizerCurve(eq.advanced, 120) : []
    readonly property var filterTypes: [
        { value: "peak", label: qsTr("Peak") },
        { value: "lowShelf", label: qsTr("Low Shelf") },
        { value: "highShelf", label: qsTr("High Shelf") }
    ]
    property string fileMessage: ""
    // A message about the filters no longer applies once they change.
    onAdvancedFiltersChanged: fileMessage = ""
    property int selectedFilter: 0
    readonly property int shownFilter: Math.max(0, Math.min(selectedFilter, advancedFilters.length - 1))
    readonly property var headphoneOptions: [{ value: "", label: qsTr("None") }].concat(
        AutoEq.profiles.map(p => ({ value: p.brand + " " + p.name, label: p.brand + " " + p.name })))

    function apply(changes) {
        player.setEqualizer(Object.assign({}, eq, changes))
    }

    // Presets are saved by their English name, so a saved one is still found after the language changes.
    function presetLabel(name) {
        const preset = presets.find(p => p.name === name)
        return preset ? preset.label : name === "Custom" ? qsTr("Custom") : name
    }

    // A boost would clip loud songs, so picking a curve lowers the preamp by its largest boost.
    function applyCurve(name, bands) {
        apply({ enabled: true, preset: name, bands: bands, preamp: -Math.max(0, Math.max(...bands)) })
    }

    function setAdvanced(changes) {
        apply({ advanced: Object.assign({ preamp: advancedPreamp, filters: advancedFilters }, changes) })
    }

    function roundHz(hz) {
        return hz < 1000 ? Math.round(hz) : Math.round(hz / 10) * 10
    }

    function setFilter(index, changes) {
        const filters = advancedFilters.slice()
        const filter = Object.assign({}, filters[index], changes)
        // Kept to what the filters can play.
        filter.hz = Math.max(20, Math.min(20000, filter.hz))
        // Gain keeps the player's ±20 dB, as an imported filter can go past the ±15 dB the curve draws.
        filter.gain = Math.max(-20, Math.min(20, filter.gain))
        filter.q = Math.max(0.1, Math.min(10, filter.q))
        filters[index] = filter
        setAdvanced({ filters: filters })
    }

    // Advanced mode first opens on the sliders' curve, so switching doesn't change the sound.
    function selectMode(mode) {
        if (mode === "advanced" && advancedFilters.length === 0) {
            const bandHz = [31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
            apply({ mode: mode, advanced: {
                preamp: eq.preamp,
                filters: bandHz.map((hz, i) => ({ type: "peak", hz: hz, gain: eq.bands[i], q: 1.41 }))
            } })
        } else {
            apply({ mode: mode })
        }
    }

    // Buttons don't take focus, so a number still being typed is saved to its own filter before the list changes.
    function finishEdit() {
        // Only while typing, so a switch or button reached with the keyboard keeps its focus.
        if (Window.activeFocusItem instanceof TextInput)
            forceActiveFocus()
    }

    function setBand(index, value) {
        const bands = eq.bands.slice()
        bands[index] = value
        apply({ bands: bands, preset: "Custom" })
    }

    component NumberField: RefineTextInput {
        id: field
        property real value: 0
        property int decimals: 1
        property string unit: ""
        signal committed(real value)
        implicitWidth: 96

        Label {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: field.unit
            color: textSecondary
            font.family: monoFont
            font.pixelSize: 11
        }

        function commit() {
            // Only typing changes the value; leaving the field must not round a finer stored value to what's shown.
            if (field.text === field.value.toFixed(field.decimals)) return
            const number = Number(field.text)
            const rounded = Number(number.toFixed(field.decimals))
            if (field.text.trim() !== "" && isFinite(number) && rounded !== field.value)
                field.committed(rounded)
        }

        Binding {
            target: field
            property: "text"
            value: field.value.toFixed(field.decimals)
            when: !field.editing
            // Applied after the focus change is handled, so leaving the field commits what was typed first.
            delayed: true
            restoreMode: Binding.RestoreNone
        }
        onSubmitted: field.commit()
        onEditingChanged: if (!editing) field.commit()
    }

    component BandSlider: Item {
        id: band
        property string label: ""
        property real value: 0
        signal moved(real value)

        readonly property real range: 12
        implicitWidth: 34
        implicitHeight: 180
        activeFocusOnTab: true
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("%1 Hz, %2 dB").arg(band.label).arg(band.value.toFixed(1))
        Keys.onUpPressed: band.moved(Math.min(range, Math.round(band.value + 1)))
        Keys.onDownPressed: band.moved(Math.max(-range, Math.round(band.value - 1)))

        Label {
            id: valueLabel
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            text: (band.value > 0 ? "+" : "") + band.value.toFixed(band.value % 1 === 0 ? 0 : 1)
            color: band.value === 0 ? silverDim : textPrimary
            font.family: monoFont
            font.pixelSize: 11
        }

        Item {
            id: track
            anchors.top: valueLabel.bottom
            anchors.bottom: freqLabel.top
            anchors.topMargin: 8
            anchors.bottomMargin: 8
            anchors.horizontalCenter: parent.horizontalCenter
            width: 24

            readonly property real zeroY: height / 2
            readonly property real valueY: height / 2 - band.value / band.range * height / 2

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 4
                height: parent.height
                radius: 2
                color: surfaceElevated
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 4
                y: Math.min(track.zeroY, track.valueY)
                height: Math.abs(track.valueY - track.zeroY)
                radius: 2
                color: recordRed
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: track.valueY - height / 2
                width: 14
                height: 14
                radius: 7
                color: textPrimary
                border.width: band.activeFocus ? 2 : 0
                border.color: accentText
            }

            MouseArea {
                anchors.fill: parent
                anchors.margins: -6
                cursorShape: Qt.PointingHandCursor
                function valueAt(y) {
                    const v = (track.height / 2 - (y - 6)) / (track.height / 2) * band.range
                    return Math.round(Math.max(-band.range, Math.min(band.range, v)) * 2) / 2
                }
                onPressed: mouse => { band.forceActiveFocus(); band.moved(valueAt(mouse.y)) }
                onPositionChanged: mouse => { if (pressed) band.moved(valueAt(mouse.y)) }
                onDoubleClicked: band.moved(0)
            }
        }

        Label {
            id: freqLabel
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            text: band.label
            color: textSecondary
            font.family: monoFont
            font.pixelSize: 11
        }
    }

    SettingRow {
        iconName: "sliders-horizontal"
        title: qsTr("Equalizer")
        subtitle: speakers.activeId !== "" ? qsTr("Not available while playing on a speaker")
                  : !root.eq.enabled ? qsTr("Shape the sound with ten bands from 31 Hz to 16 kHz")
                  : root.advanced ? (root.advancedFilters.length === 1 ? qsTr("On · Advanced · 1 filter")
                                                        : qsTr("On · Advanced · %1 filters").arg(root.advancedFilters.length))
                  : qsTr("On · %1").arg(root.presetLabel(root.eq.preset))

        SettingSwitch {
            checked: !!root.eq.enabled
            Accessible.name: qsTr("Turn on the equalizer")
            onToggled: val => root.apply({ enabled: val })
        }
    }

    SettingDivider {}

    SettingRow {
        iconName: "list"
        title: qsTr("Mode")
        subtitle: root.advanced ? qsTr("Up to ten filters, each with its own frequency, gain and width")
                                : qsTr("Ten sliders, with presets and headphone corrections")

        SettingSegmentedControl {
            options: [{ value: "simple", label: qsTr("Simple") }, { value: "advanced", label: qsTr("Advanced") }]
            selectedValue: root.advanced ? "advanced" : "simple"
            onOptionSelected: value => root.selectMode(value)
        }
    }

    SettingDivider {}

    SettingRow {
        iconName: "speaker"
        title: qsTr("Separate for Each Output")
        subtitle: qsTr("Speakers, headphones and each other output keep their own equalizer; a new one starts from the current settings")

        SettingSwitch {
            checked: player.equalizerPerOutput
            Accessible.name: qsTr("Separate equalizer for each output")
            // A number still being typed belongs to the curve shown now, not the one this switch brings back.
            onToggled: val => {
                root.finishEdit()
                player.equalizerPerOutput = val
            }
        }
    }

    SettingDivider { visible: !root.advanced }

    SettingChoiceGroup {
        visible: !root.advanced
        iconName: "audio-lines"
        title: qsTr("Preset")
        subtitle: qsTr("Starting points you can adjust band by band")
        forceMenu: true
        options: root.presets.map(p => ({ value: p.name, label: p.label }))
            .concat(root.presets.some(p => p.name === root.eq.preset) ? [] : [{ value: root.eq.preset, label: root.eq.preset }])
        selectedValue: root.eq.preset
        onOptionSelected: value => {
            const preset = root.presets.find(p => p.name === value)
            if (preset)
                root.applyCurve(preset.name, preset.bands)
        }
    }

    SettingDivider { visible: !root.advanced }

    SettingChoiceGroup {
        visible: !root.advanced
        iconName: "headphones"
        title: qsTr("Headphone Correction")
        subtitle: qsTr("Measured curves from the AutoEq project that even out your headphones")
        forceMenu: true
        options: root.headphoneOptions
        selectedValue: root.headphoneOptions.some(o => o.value === root.eq.preset) ? root.eq.preset : ""
        onOptionSelected: value => {
            const profile = AutoEq.profiles.find(p => p.brand + " " + p.name === value)
            if (profile)
                root.applyCurve(value, profile.bands)
            else
                root.applyCurve(root.presets[0].name, root.presets[0].bands)
        }
    }

    SettingDivider { visible: !root.advanced }

    RowLayout {
        visible: !root.advanced
        Layout.fillWidth: true
        Layout.topMargin: 16
        Layout.bottomMargin: 16
        spacing: 0
        opacity: root.eq.enabled ? 1 : 0.5

        BandSlider {
            label: qsTr("PRE")
            value: root.eq.preamp
            onMoved: value => root.apply({ preamp: value })
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            color: borderSubtle
        }

        Repeater {
            model: root.bandLabels

            delegate: Item {
                Layout.fillWidth: true
                implicitHeight: 180

                BandSlider {
                    anchors.horizontalCenter: parent.horizontalCenter
                    label: modelData
                    value: root.eq.bands[index]
                    onMoved: value => root.setBand(index, value)
                }
            }
        }
    }

    SettingDivider {}

    SettingRow {
        visible: !root.advanced
        iconName: "rotate-ccw"
        title: qsTr("Reset")
        subtitle: qsTr("Set every band and the preamp back to 0 dB")

        SettingButton {
            text: qsTr("Reset")
            onClicked: root.apply({ preset: root.presets[0].name, bands: root.presets[0].bands, preamp: 0 })
        }
    }

    Item {
        id: curveView
        visible: root.advanced
        Layout.fillWidth: true
        Layout.leftMargin: 20
        Layout.rightMargin: 20
        Layout.topMargin: 16
        implicitHeight: 260
        opacity: root.eq.enabled ? 1 : 0.5

        readonly property real rangeDb: 15
        readonly property real plotHeight: height - 24
        function yFor(db) {
            return plotHeight / 2 - Math.max(-rangeDb, Math.min(rangeDb, db)) / rangeDb * (plotHeight / 2 - 14)
        }
        function xFor(hz) {
            return Math.log(hz / 20) / Math.log(1000) * width
        }
        function hzAt(x) {
            return 20 * Math.pow(1000, Math.max(0, Math.min(1, x / width)))
        }
        function dbAt(y) {
            return (plotHeight / 2 - y) / (plotHeight / 2 - 14) * rangeDb
        }

        Rectangle {
            width: parent.width
            height: curveView.plotHeight
            radius: 12
            color: surfaceInput
        }

        Repeater {
            model: [12, 6, 0, -6, -12]

            Item {
                required property int modelData
                width: curveView.width
                y: curveView.yFor(modelData)

                Rectangle {
                    width: parent.width
                    height: 1
                    color: modelData === 0 ? borderVariant : borderSubtle
                }

                Label {
                    x: 8
                    anchors.bottom: parent.top
                    text: (modelData > 0 ? "+" : "") + modelData
                    color: textSecondary
                    font.family: monoFont
                    font.pixelSize: 10
                }
            }
        }

        Repeater {
            model: [{ hz: 100, label: "100" }, { hz: 1000, label: "1K" }, { hz: 10000, label: "10K" }]

            Item {
                required property var modelData
                x: curveView.xFor(modelData.hz)
                height: curveView.height

                Rectangle {
                    width: 1
                    height: curveView.plotHeight
                    color: borderSubtle
                }

                Label {
                    anchors.horizontalCenter: parent.left
                    anchors.bottom: parent.bottom
                    text: modelData.label
                    color: textSecondary
                    font.family: monoFont
                    font.pixelSize: 11
                }
            }
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: recordRed
                strokeWidth: 2.5
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin

                // Drawn without the preamp, so each filter's handle sits on the curve it shapes.
                PathPolyline {
                    path: root.curve.map((db, i) => Qt.point(i / Math.max(1, root.curve.length - 1) * curveView.width,
                                                             curveView.yFor(db - root.advancedPreamp)))
                }
            }
        }

        Repeater {
            model: root.advanced ? root.advancedFilters.length : 0

            Rectangle {
                id: handle
                required property int index
                readonly property var filter: root.advancedFilters[index]
                readonly property bool selected: root.shownFilter === index
                width: selected ? 30 : 26
                height: width
                radius: width / 2
                x: curveView.xFor(filter.hz) - width / 2
                y: curveView.yFor(Math.max(-curveView.rangeDb, Math.min(curveView.rangeDb, filter.gain))) - height / 2
                z: selected ? 2 : 1
                color: surfaceCard
                border.width: selected ? 3 : 1.5
                border.color: activeFocus ? textPrimary : recordRed
                activeFocusOnTab: true
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Filter %1, %2 Hz, %3 dB").arg(index + 1).arg(Math.round(filter.hz)).arg(filter.gain.toFixed(1))
                onActiveFocusChanged: if (activeFocus) root.selectedFilter = index
                Keys.onLeftPressed: root.setFilter(index, { hz: root.roundHz(filter.hz / Math.pow(2, 1 / 6)) })
                Keys.onRightPressed: root.setFilter(index, { hz: root.roundHz(filter.hz * Math.pow(2, 1 / 6)) })
                Keys.onUpPressed: root.setFilter(index, { gain: Math.round((filter.gain + 0.5) * 2) / 2 })
                Keys.onDownPressed: root.setFilter(index, { gain: Math.round((filter.gain - 0.5) * 2) / 2 })

                Label {
                    anchors.centerIn: parent
                    text: handle.index + 1
                    color: handle.selected ? accentText : textSecondary
                    font.family: monoFont
                    font.pixelSize: 11
                    font.bold: handle.selected
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -6
                    cursorShape: Qt.SizeAllCursor
                    preventStealing: true
                    // Gain moves by how far the pointer moves from where it was pressed, so a sideways drag keeps a
                    // gain beyond what the curve draws.
                    property real startY: 0
                    property real startGain: 0
                    // Mapped before the handle grows on selection, which moves it. Focus moves first, so a number
                    // being typed is saved to the filter it was typed for.
                    onPressed: mouse => {
                        startY = mapToItem(curveView, mouse.x, mouse.y).y
                        handle.forceActiveFocus()
                        root.selectedFilter = handle.index
                        startGain = handle.filter.gain
                    }
                    onPositionChanged: mouse => {
                        if (!pressed)
                            return
                        const point = mapToItem(curveView, mouse.x, mouse.y)
                        // Rounded only once the pointer has moved up or down, so a sideways drag keeps the gain exactly.
                        const gain = point.y === startY ? startGain
                                                         : Math.round((startGain + curveView.dbAt(point.y) - curveView.dbAt(startY)) * 10) / 10
                        root.setFilter(handle.index, {
                            hz: root.roundHz(curveView.hzAt(point.x)),
                            gain: gain
                        })
                    }
                    onWheel: wheel => root.setFilter(handle.index, {
                        q: Math.round(Math.max(0.1, Math.min(10, handle.filter.q * Math.pow(1.15, wheel.angleDelta.y / 120))) * 100) / 100
                    })
                }
            }
        }
    }

    SettingDivider { visible: root.advanced }

    SettingRow {
        id: filterEditor
        readonly property var filter: root.advancedFilters[root.shownFilter] || null
        visible: root.advanced && filter !== null
        iconName: "sliders-horizontal"
        title: qsTr("Filter %1").arg(root.shownFilter + 1)
        subtitle: qsTr("Drag its point on the curve, or scroll over the point to make it narrower or wider")

        NumberField {
            accessibleName: qsTr("Filter %1 frequency in hertz").arg(root.shownFilter + 1)
            unit: qsTr("Hz")
            value: filterEditor.filter ? filterEditor.filter.hz : 0
            decimals: 0
            onCommitted: value => root.setFilter(root.shownFilter, { hz: value })
        }

        NumberField {
            accessibleName: qsTr("Filter %1 gain in decibels").arg(root.shownFilter + 1)
            unit: qsTr("dB")
            value: filterEditor.filter ? filterEditor.filter.gain : 0
            onCommitted: value => root.setFilter(root.shownFilter, { gain: value })
        }

        NumberField {
            accessibleName: qsTr("Filter %1 width as Q").arg(root.shownFilter + 1)
            unit: "Q"
            value: filterEditor.filter ? filterEditor.filter.q : 0
            decimals: 2
            onCommitted: value => root.setFilter(root.shownFilter, { q: value })
        }

        SettingButton {
            iconName: "x"
            accessibleName: qsTr("Remove filter %1").arg(root.shownFilter + 1)
            onClicked: {
                root.finishEdit()
                const filters = root.advancedFilters.slice()
                filters.splice(root.shownFilter, 1)
                root.setAdvanced({ filters: filters })
            }
        }
    }

    SettingDivider { visible: filterEditor.visible }

    SettingRow {
        visible: filterEditor.visible
        iconName: "audio-lines"
        title: qsTr("Type")
        subtitle: qsTr("A peak changes the sound around its frequency; a shelf changes everything below or above it")

        SettingSegmentedControl {
            options: root.filterTypes
            selectedValue: filterEditor.filter ? filterEditor.filter.type : ""
            onOptionSelected: value => root.setFilter(root.shownFilter, { type: value })
        }
    }

    SettingDivider { visible: filterEditor.visible }

    SettingRow {
        visible: root.advanced
        iconName: "volume-2"
        title: qsTr("Preamp")
        subtitle: qsTr("Turns everything down so boosts don't distort")

        NumberField {
            accessibleName: qsTr("Preamp in decibels")
            unit: qsTr("dB")
            value: root.advancedPreamp
            onCommitted: value => root.setAdvanced({ preamp: value })
        }

        SettingButton {
            text: qsTr("Prevent Clipping")
            Accessible.description: qsTr("Lowers the preamp by the loudest boost, so loud songs are less likely to distort")
            onClicked: {
                root.finishEdit()
                const needed = -Math.ceil(player.equalizerPeakDb(root.eq.advanced) * 10) / 10
                root.setAdvanced({ preamp: Math.min(root.advancedPreamp, Math.max(-30, needed)) })
                // Set after the change, which clears messages. The preamp goes down to -30 dB, which some stacks of
                // boosts need more than.
                root.fileMessage = needed < -30 ? qsTr("These boosts need more than 30 dB less preamp, so loud songs can still distort. Lower some filters.") : ""
            }
        }
    }

    SettingDivider { visible: root.advanced }

    SettingRow {
        visible: root.advanced
        iconName: "list"
        title: root.advancedFilters.length === 0 ? qsTr("No Filters Yet") : qsTr("Filters")
        subtitle: root.fileMessage !== "" ? root.fileMessage
                  : root.advancedFilters.length === 0 ? qsTr("Add one, or import a headphone correction file")
                  : qsTr("%1 of 10").arg(root.advancedFilters.length)

        SettingButton {
            iconName: "plus"
            text: qsTr("Add")
            accessibleName: qsTr("Add filter")
            enabled: root.advancedFilters.length < 10
            onClicked: {
                root.finishEdit()
                root.setAdvanced({ filters: root.advancedFilters.concat([{ type: "peak", hz: 1000, gain: 0, q: 1.41 }]) })
                root.selectedFilter = root.advancedFilters.length - 1
            }
        }

        SettingButton {
            text: qsTr("Import")
            onClicked: importDialog.open()
        }

        SettingButton {
            text: qsTr("Export")
            enabled: root.advancedFilters.length > 0
            onClicked: exportDialog.open()
        }

        SettingButton {
            text: qsTr("Clear")
            destructive: true
            enabled: root.advancedFilters.length > 0
            onClicked: clearConfirm.open()
        }
    }

    ConfirmPopup {
        id: clearConfirm
        iconName: "sliders-horizontal"
        title: qsTr("Clear All Filters?")
        message: qsTr("Export them first if you want to keep them.")
        confirmText: qsTr("Clear")
        destructive: true
        onConfirmed: {
            root.finishEdit()
            root.setAdvanced({ preamp: 0, filters: [] })
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Import Equalizer Filters")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Text files (*.txt)"), qsTr("All files (*.*)")]
        onAccepted: {
            const text = appSettings.readTextFile(selectedFile, 64 * 1024)
            const advanced = player.equalizerFromText(text)
            if (!advanced.filters) {
                root.fileMessage = text === "" ? qsTr("That file is empty, or couldn't be read. Filter files are under 64 KB.")
                                               : qsTr("That file has no Filter lines to import.")
                return
            }
            const skipped = advanced.skipped || 0
            delete advanced.skipped
            root.apply({ enabled: true, mode: "advanced", advanced: advanced })
            // Set here too, as an import that changes nothing doesn't change the filters.
            root.fileMessage = skipped > 0 ? qsTr("%n filter(s) in that file can't be used here and were left out.", "", skipped) : ""
        }
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export Equalizer Filters")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Text files (*.txt)")]
        defaultSuffix: "txt"
        onAccepted: root.fileMessage = appSettings.exportTextFile(selectedFile, player.equalizerText(root.eq.advanced))
                                       ? qsTr("Filters exported.") : qsTr("Couldn't write to that file.")
    }
}
