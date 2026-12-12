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
        { label: qsTr("Flat"), bands: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0] },
        { label: qsTr("Bass Boost"), bands: [6, 5, 4, 2, 0, 0, 0, 0, 0, 0] },
        { label: qsTr("Treble Boost"), bands: [0, 0, 0, 0, 0, 0, 1, 3, 5, 6] },
        { label: qsTr("Vocal"), bands: [-2, -2, -1, 0, 2, 3, 3, 2, 0, -1] },
        { label: qsTr("Loudness"), bands: [4, 3, 1, 0, -1, -1, 0, 1, 3, 4] }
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
    property int selectedFilter: 0
    readonly property int shownFilter: Math.max(0, Math.min(selectedFilter, advancedFilters.length - 1))
    readonly property var headphoneOptions: [{ value: "", label: qsTr("None") }].concat(
        AutoEq.profiles.map(p => ({ value: p.brand + " " + p.name, label: p.brand + " " + p.name })))

    function apply(changes) {
        player.setEqualizer(Object.assign({}, eq, changes))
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
        filters[index] = Object.assign({}, filters[index], changes)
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
            const number = Number(field.text)
            if (field.text.trim() !== "" && isFinite(number) && number !== field.value)
                field.committed(number)
        }

        Binding {
            target: field
            property: "text"
            value: field.value.toFixed(field.decimals)
            when: !field.activeFocus
            restoreMode: Binding.RestoreNone
        }
        onSubmitted: field.commit()
        onActiveFocusChanged: if (!activeFocus) field.commit()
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
        Accessible.name: band.label + " Hz, " + band.value.toFixed(1) + " dB"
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
        subtitle: !root.eq.enabled ? qsTr("Shape the sound with ten bands from 31 Hz to 16 kHz")
                  : root.advanced ? (root.advancedFilters.length === 1 ? qsTr("On · Advanced · 1 filter")
                                                        : qsTr("On · Advanced · %1 filters").arg(root.advancedFilters.length))
                  : qsTr("On · %1").arg(root.eq.preset)

        SettingSwitch {
            checked: !!root.eq.enabled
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
            onToggled: val => player.equalizerPerOutput = val
        }
    }

    SettingDivider { visible: !root.advanced }

    SettingChoiceGroup {
        visible: !root.advanced
        iconName: "audio-lines"
        title: qsTr("Preset")
        subtitle: qsTr("Starting points you can adjust band by band")
        forceMenu: true
        options: root.presets.map(p => ({ value: p.label, label: p.label }))
            .concat(root.presets.some(p => p.label === root.eq.preset) ? [] : [{ value: root.eq.preset, label: root.eq.preset }])
        selectedValue: root.eq.preset
        onOptionSelected: value => {
            const preset = root.presets.find(p => p.label === value)
            if (preset)
                root.applyCurve(preset.label, preset.bands)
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
                root.applyCurve("Flat", root.presets[0].bands)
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
            onClicked: root.apply({ preset: "Flat", bands: root.presets[0].bands, preamp: 0 })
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
                strokeColor: "transparent"
                fillColor: Qt.alpha(recordRed, 0.08)

                PathPolyline {
                    path: [Qt.point(0, curveView.yFor(0))]
                          .concat(root.curve.map((db, i) => Qt.point(i / Math.max(1, root.curve.length - 1) * curveView.width,
                                                                     curveView.yFor(db - root.advancedPreamp))))
                          .concat([Qt.point(curveView.width, curveView.yFor(0))])
                }
            }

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
                y: curveView.yFor(filter.gain) - height / 2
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
                    onPressed: root.selectedFilter = handle.index
                    onPositionChanged: mouse => {
                        if (!pressed)
                            return
                        const point = mapToItem(curveView, mouse.x, mouse.y)
                        root.setFilter(handle.index, {
                            hz: root.roundHz(curveView.hzAt(point.x)),
                            gain: Math.round(Math.max(-15, Math.min(15, curveView.dbAt(point.y))) * 10) / 10
                        })
                    }
                    onWheel: wheel => root.setFilter(handle.index, {
                        q: Math.round(Math.max(0.1, Math.min(10, handle.filter.q * Math.pow(1.15, wheel.angleDelta.y / 120))) * 100) / 100
                    })
                }
            }
        }
    }

    RowLayout {
        id: filterEditor
        visible: root.advanced && root.advancedFilters.length > 0
        Layout.fillWidth: true
        Layout.leftMargin: 20
        Layout.rightMargin: 20
        Layout.topMargin: 18
        spacing: 14

        readonly property var filter: root.advancedFilters[root.shownFilter] || null

        component FieldLabel: Label {
            color: textSecondary
            font.family: displayFont
            font.pixelSize: 11
        }

        Label {
            Layout.alignment: Qt.AlignBottom
            Layout.bottomMargin: 10
            Layout.minimumWidth: 64
            text: qsTr("Filter %1").arg(root.shownFilter + 1)
            color: textPrimary
            font.family: displayFont
            font.pixelSize: 14
            font.bold: true
        }

        ColumnLayout {
            spacing: 4
            FieldLabel { text: qsTr("Type") }
            SettingSegmentedControl {
                options: root.filterTypes
                selectedValue: filterEditor.filter ? filterEditor.filter.type : ""
                onOptionSelected: value => root.setFilter(root.shownFilter, { type: value })
            }
        }

        ColumnLayout {
            spacing: 4
            FieldLabel { text: qsTr("Frequency (Hz)") }
            NumberField {
                accessibleName: qsTr("Filter %1 frequency in hertz").arg(root.shownFilter + 1)
                value: filterEditor.filter ? filterEditor.filter.hz : 0
                decimals: 0
                onCommitted: value => root.setFilter(root.shownFilter, { hz: value })
            }
        }

        ColumnLayout {
            spacing: 4
            FieldLabel { text: qsTr("Gain (dB)") }
            NumberField {
                accessibleName: qsTr("Filter %1 gain in decibels").arg(root.shownFilter + 1)
                value: filterEditor.filter ? filterEditor.filter.gain : 0
                onCommitted: value => root.setFilter(root.shownFilter, { gain: value })
            }
        }

        ColumnLayout {
            spacing: 4
            FieldLabel { text: qsTr("Width (Q)") }
            NumberField {
                accessibleName: qsTr("Filter %1 width as Q").arg(root.shownFilter + 1)
                value: filterEditor.filter ? filterEditor.filter.q : 0
                decimals: 2
                onCommitted: value => root.setFilter(root.shownFilter, { q: value })
            }
        }

        Item { Layout.fillWidth: true }

        SettingButton {
            Layout.alignment: Qt.AlignBottom
            iconName: "x"
            accessibleName: qsTr("Remove filter %1").arg(root.shownFilter + 1)
            onClicked: {
                const filters = root.advancedFilters.slice()
                filters.splice(root.shownFilter, 1)
                root.setAdvanced({ filters: filters })
            }
        }
    }

    Label {
        visible: root.advanced
        Layout.fillWidth: true
        Layout.leftMargin: 20
        Layout.rightMargin: 20
        Layout.topMargin: 10
        text: root.fileMessage !== "" ? root.fileMessage
              : root.advancedFilters.length > 0
                ? qsTr("Drag a point to set its frequency and gain. Scroll over it to make it narrower or wider.")
                : qsTr("No filters yet. Add one, or import a headphone correction file.")
        color: textSecondary
        font.family: displayFont
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }

    SettingDivider {
        visible: root.advanced
        Layout.topMargin: 14
    }

    RowLayout {
        visible: root.advanced
        Layout.fillWidth: true
        Layout.leftMargin: 20
        Layout.rightMargin: 20
        Layout.topMargin: 14
        Layout.bottomMargin: 16
        spacing: 10

        Label {
            text: qsTr("Preamp")
            color: textPrimary
            font.family: displayFont
            font.pixelSize: 14
        }

        NumberField {
            accessibleName: qsTr("Preamp in decibels")
            unit: qsTr("dB")
            value: root.advancedPreamp
            onCommitted: value => root.setAdvanced({ preamp: value })
        }

        SettingButton {
            text: qsTr("Prevent Clipping")
            accessibleName: qsTr("Lower the preamp so the loudest boost can't distort")
            onClicked: {
                const boost = Math.max(...root.curve) - root.advancedPreamp
                root.setAdvanced({ preamp: -Math.ceil(Math.max(0, boost) * 10) / 10 })
            }
        }

        Item { Layout.fillWidth: true }

        SettingButton {
            iconName: "plus"
            text: qsTr("Add")
            accessibleName: qsTr("Add filter")
            visible: root.advancedFilters.length < 10
            onClicked: {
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
            enabled: root.advancedFilters.length > 0
            onClicked: root.setAdvanced({ preamp: 0, filters: [] })
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Import Equalizer Filters")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Text files (*.txt)"), qsTr("All files (*.*)")]
        onAccepted: {
            const advanced = player.equalizerFromText(appSettings.readTextFile(selectedFile))
            if (!advanced.filters) {
                root.fileMessage = qsTr("That file has no Filter lines to import.")
                return
            }
            root.fileMessage = ""
            root.apply({ enabled: true, mode: "advanced", advanced: advanced })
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
