import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Milestones.js" as Milestones

// Every milestone of a record, set out like the record itself: how many on the tape counter, how many of each tier,
// each ladder's steps as tiles with the next one's meter, and the artists on a shelf. A reached one opens its poster.
Rectangle {
    id: root
    property string period: ""
    property var milestones: []
    // The record's minutes and plays, so the whole ladder shows with the next step; a month shows only what it reached.
    property var totals: null

    readonly property var shelf: Milestones.artistShelf(milestones)
    readonly property var best: Milestones.best(milestones)

    // Counts each time the page opens, so its counter counts up again.
    property int entry: 0
    onVisibleChanged: if (visible) entry++

    signal backRequested()
    signal shareRequested(var milestone)

    function reachedOf(kind) {
        const reached = {}
        milestones.forEach(m => { if (!m.artist && m.kind === kind) reached[m.threshold] = m })
        return reached
    }

    function dateText(ms) {
        return new Date(ms).toLocaleDateString(Qt.locale(), "d MMM yyyy")
    }

    color: surfaceDeep
    focus: visible
    Keys.onEscapePressed: root.backRequested()

    component RungTile : Rectangle {
        id: tile
        property real threshold: 0
        property string unit: ""
        property var milestone: null
        property real progress: -1
        readonly property bool reached: milestone !== null
        readonly property var tier: Milestones.tier(threshold)

        implicitHeight: tileRow.implicitHeight + 28
        radius: 12
        color: surfaceCard
        border.width: 1
        border.color: reached ? Qt.alpha(tier.color, tileMouse.containsMouse || activeFocus ? 0.7 : 0.35) : borderSubtle
        opacity: reached || progress >= 0 ? 1 : 0.5

        Accessible.role: reached ? Accessible.Button : Accessible.StaticText
        Accessible.name: Milestones.tierName(tier.name) + ", " + threshold + " " + unit
        Accessible.onPressAction: if (reached) root.shareRequested(milestone)
        activeFocusOnTab: reached
        Keys.onReturnPressed: root.shareRequested(milestone)
        Keys.onEnterPressed: root.shareRequested(milestone)
        // Space opens the poster rather than reaching the play/pause shortcut.
        Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Space
        Keys.onSpacePressed: event => { if (!event.isAutoRepeat) root.shareRequested(milestone) }

        RowLayout {
            id: tileRow
            anchors.fill: parent
            anchors.margins: 14
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: Milestones.tierName(tile.tier.name).toUpperCase()
                    color: tile.reached ? tile.tier.color : silverDim
                    font.family: monoFont
                    font.pixelSize: 10
                    font.weight: Font.Bold
                    font.letterSpacing: 1.2
                }

                RowLayout {
                    spacing: 8

                    TapeCounter {
                        value: tile.threshold
                        padTo: 0
                        lit: tile.reached
                    }

                    Label {
                        Layout.fillWidth: true
                        text: tile.unit
                        color: textSecondary
                        font.family: bodyFont
                        font.pixelSize: 13
                        elide: Text.ElideRight
                    }
                }

                Label {
                    text: tile.reached ? qsTr("Reached %1").arg(root.dateText(tile.milestone.at))
                        : tile.progress >= 0 ? qsTr("Next · %1% there").arg(Math.floor(tile.progress * 100))
                        : qsTr("Still to come")
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 12
                }

                LevelMeter {
                    visible: !tile.reached && tile.progress >= 0
                    progress: tile.progress
                    litColor: tile.tier.color
                }
            }

            MilestoneRecord {
                Layout.preferredWidth: 56
                Layout.preferredHeight: 56
                threshold: tile.threshold
                reached: tile.reached
            }
        }

        MouseArea {
            id: tileMouse
            anchors.fill: parent
            enabled: tile.reached
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.shareRequested(tile.milestone)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 28
            Layout.topMargin: 12
            Layout.bottomMargin: 8
            spacing: 10

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "chevron-left"
                tooltipText: qsTr("Back")
                onClicked: root.backRequested()
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Milestones")
                color: textPrimary
                font.family: displayFont
                font.pixelSize: 20
                font.weight: Font.Bold
            }
        }

        AppFlickable {
            id: scroll
            bottomMargin: window.pageBottomInset
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: AutoHideScrollBar {}
            contentWidth: width
            contentHeight: content.implicitHeight + 48

            ColumnLayout {
                id: content
                x: 28
                y: 8
                width: Math.max(100, scroll.width - 56)
                spacing: 12

                OverlineLabel {
                    text: qsTr("Milestones // %1").arg(root.period)
                }

                RowLayout {
                    spacing: 10

                    TapeCounter {
                        value: root.milestones.length
                        large: true
                        entry: root.entry
                    }

                    Label {
                        Layout.alignment: Qt.AlignBottom
                        text: qsTr("Reached").toUpperCase()
                        color: textSecondary
                        font.family: monoFont
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: root.best
                        ? qsTr("Highest: %1, %2").arg(root.best.artist || (root.best.kind === "minutes" ? qsTr("Listening time") : qsTr("Songs played")))
                                                 .arg(Number(root.best.threshold).toLocaleString(Qt.locale(), "f", 0))
                        : qsTr("The first one comes at 100 minutes or plays")
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 14
                    wrapMode: Text.Wrap
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    implicitHeight: tierRow.implicitHeight + 28
                    radius: 12
                    color: surfaceCard
                    border.width: 1
                    border.color: borderSubtle

                    RowLayout {
                        id: tierRow
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 0

                        Repeater {
                            model: Milestones.tiers

                            ColumnLayout {
                                id: tierColumn
                                required property var modelData
                                readonly property int count: root.milestones.filter(m => Milestones.tier(m.threshold).name === modelData.name).length
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                spacing: 6

                                MilestoneRecord {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 36
                                    Layout.preferredHeight: 36
                                    threshold: tierColumn.modelData.upTo === Infinity ? 100000 : tierColumn.modelData.upTo
                                    reached: tierColumn.count > 0
                                }

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: tierColumn.count
                                    color: tierColumn.count > 0 ? textPrimary : silverDim
                                    font.family: monoFont
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold
                                }

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: Milestones.tierName(tierColumn.modelData.name).toUpperCase()
                                    color: tierColumn.count > 0 ? tierColumn.modelData.color : silverDim
                                    font.family: monoFont
                                    font.pixelSize: 10
                                    font.letterSpacing: 1.2
                                }
                            }
                        }
                    }
                }

                Repeater {
                    model: [
                        { kind: "minutes", label: qsTr("Listening time"), unit: qsTr("minutes listened") },
                        { kind: "plays", label: qsTr("Songs played"), unit: qsTr("songs played through") }
                    ]

                    ColumnLayout {
                        id: ladder
                        required property var modelData
                        readonly property var reached: root.reachedOf(modelData.kind)
                        readonly property real total: root.totals ? root.totals[modelData.kind] : 0
                        readonly property var rungs: root.totals ? Milestones.steps
                            : Object.keys(reached).map(Number).sort((a, b) => a - b)
                        readonly property int nextStep: root.totals ? Milestones.next(total) : 0
                        Layout.fillWidth: true
                        visible: rungs.length > 0
                        spacing: 10

                        SectionLabel {
                            Layout.leftMargin: 0
                            text: ladder.modelData.label
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: Math.max(1, Math.floor((content.width + 12) / 300))
                            columnSpacing: 12
                            rowSpacing: 12

                            Repeater {
                                model: ladder.rungs

                                RungTile {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    threshold: modelData
                                    unit: ladder.modelData.unit
                                    milestone: ladder.reached[modelData] || null
                                    progress: modelData === ladder.nextStep ? ladder.total / modelData : -1
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.shelf.length > 0
                    spacing: 10

                    SectionLabel {
                        Layout.leftMargin: 0
                        text: qsTr("Artists")
                    }

                    AppListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 196
                        orientation: ListView.Horizontal
                        spacing: 16
                        clip: false
                        model: root.shelf

                        delegate: CardBase {
                            id: artistCard
                            required property var modelData
                            width: 148
                            height: 196
                            accessibleName: modelData.artist
                            onClicked: root.shareRequested(modelData)

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 8

                                MilestoneRecord {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 128
                                    Layout.preferredHeight: 128
                                    threshold: artistCard.modelData.threshold
                                    artist: artistCard.modelData.artist
                                }

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: artistCard.modelData.artist
                                    color: artistCard.highlighted ? recordRedHover : textPrimary
                                    font.family: displayFont
                                    font.pixelSize: 14
                                    font.weight: Font.Bold
                                    elide: Text.ElideRight
                                }

                                Label {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("%1 plays · %2")
                                        .arg(Number(artistCard.modelData.threshold).toLocaleString(Qt.locale(), "f", 0))
                                        .arg(Milestones.tierName(Milestones.tier(artistCard.modelData.threshold).name))
                                    color: textSecondary
                                    font.family: monoFont
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
