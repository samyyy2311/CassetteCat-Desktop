import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import QtQuick.Window
import "RecordCards.js" as RecordCards
import "RecordPeriods.js" as RecordPeriods

Item {
    id: root
    // Blank while loading, so the header doesn't read as an empty record.
    readonly property string countText: !recordReady ? "" : qsTr("%n play(s)", "", root.totalPlays) + " • " + qsTr("%n track(s)", "", root.uniquePlayed)

    required property var appWindow
    property alias searchBox: recordSearchBar
    property var tracks: []
    // All-time totals from the listening log, which holds this computer's listens and the phone's.
    property var listenTotals: ({})
    // Until the log has been read once, the page waits behind the loading bar rather than showing itself empty.
    property bool recordReady: false

    property string currentTab: "overview"
    // Songs, Artists and Albums rank by plays, or by listening time, which suits long tracks better.
    property bool rankByMinutes: false

    // Set once the page is made, which loads the record; a binding here would load it again as the page is built in
    // the background.
    property int recapYear: 0
    property int recapMonth: -1
    // Days picked instead, as {from, to}: the start of the first and of the day after the last, in ms.
    property var recapDays: null
    // A year of its own, rather than a month of one or days picked, which have no year's extras.
    readonly property bool recapIsYear: recapMonth < 0 && !recapDays
    // What the recap on screen covers; it stays until the next one picked is worked out, so nothing shifts meanwhile.
    readonly property bool shownIsYear: recap.month === -1 && !recap.to
    readonly property string shownPeriod: recap.to ? daysLabel({ from: recap.from, to: recap.to })
        : recap.month >= 0 ? monthName(recap.month) + " " + recap.year : "" + (recap.year || "")
    property var recapYears: []
    property var recap: ({})
    property var recapSongs: []
    property var recapArtists: []
    property var recapAlbums: []
    property var recapGenres: []
    readonly property bool recapHasPlays: (recap.plays || 0) > 0
    // A year or a month plays as a Rewind once it holds an hour of listening, as on the phone; days picked don't.
    readonly property bool recapPlayable: recapHasPlays && !recap.to && (recap.listenedMs || 0) >= 60 * 60000
    // A year or month just picked is shown once worked out; until then its posters would mix the two periods.
    readonly property bool recapLoaded: recap.year === recapYear && recap.month === recapMonth
        && recap.from === (recapDays ? recapDays.from : 0)
    readonly property string weekOfText: qsTr("Week of %1").arg(
        new Date(listenTotals.weekStart || 0).toLocaleDateString(Qt.locale(), "d MMM"))
    // Counts each time the record comes into view, from another page, from another window or from another of its
    // tabs, so its counters count up and its charts rise again. Scrolling doesn't.
    property int entry: 0
    property real growth: 1
    property real appear: 0

    function replay() {
        if (!recordReady) return
        entry++
        growthAnimation.restart()
    }

    // How far a chart's column has risen: they rise one after another from the left, each easing to a stop.
    function rise(index, count) {
        const t = Math.min(1, Math.max(0, growth * 1.6 - index / count * 0.6))
        return 1 - Math.pow(1 - t, 3)
    }

    NumberAnimation {
        id: growthAnimation
        target: root
        property: "growth"
        from: 0
        to: 1
        duration: 900
    }

    NumberAnimation {
        id: appearAnimation
        target: root
        property: "appear"
        to: 1
        duration: 260
    }

    onRecordReadyChanged: if (recordReady) {
        appearAnimation.start()
        replay()
    }
    onCurrentTabChanged: replay()

    Connections {
        target: Qt.application
        function onStateChanged() {
            // Coming back from one of the record's own dialogs, such as saving a poster, isn't coming back to the record.
            if (Qt.application.state === Qt.ApplicationActive && !posterDialog.opened && !importDialog.opened)
                root.replay()
        }
    }

    // The Rewind counter shows minutes, or hours and minutes once clicked.
    property bool counterInMinutes: true
    // The milestones page, {period, milestones, totals, cardLabel}, while it's open.
    property var milestonesView: null
    property bool historyOpen: false

    // Lists from C++ arrive as sequence objects; plain arrays keep Array methods available.
    function toArray(list) {
        const result = []
        for (let i = 0; i < (list ? list.length : 0); ++i) result.push(list[i])
        return result
    }

    function refreshRecord() {
        library.loadListeningRecord(recapYear, recapMonth, recapDays ? recapDays.from : 0, recapDays ? recapDays.to : 0)
    }

    function showYear(year) {
        recapDays = null
        recapMonth = -1
        recapYear = year
    }

    // The days picked as the locale writes a date range, with the year only when it isn't this one.
    function daysLabel(days) {
        const first = new Date(days.from)
        const last = new Date(days.to - 1)
        const thisYear = new Date().getFullYear()
        const format = date => date.toLocaleDateString(Qt.locale(), date.getFullYear() === thisYear ? "d MMM" : "d MMM yyyy")
        return first.toDateString() === last.toDateString() ? format(first) : format(first) + " – " + format(last)
    }

    function minutesText(ms) {
        return ms < 60000 ? qsTr("< 1 min") : qsTr("%1 min").arg(Math.floor(ms / 60000).toLocaleString(Qt.locale(), "f", 0))
    }

    // How long ago a listen was, to the minute, or its date after a week.
    function agoText(at) {
        const minutes = Math.floor((Date.now() - at) / 60000)
        if (minutes < 1) return qsTr("Just now")
        if (minutes < 60) return qsTr("%n minute(s) ago", "", minutes)
        if (minutes < 24 * 60) return qsTr("%n hour(s) ago", "", Math.floor(minutes / 60))
        if (minutes < 7 * 24 * 60) return qsTr("%n day(s) ago", "", Math.floor(minutes / (24 * 60)))
        const date = new Date(at)
        return date.toLocaleDateString(Qt.locale(), date.getFullYear() === new Date().getFullYear() ? "d MMM" : "d MMM yyyy")
    }

    Component.onCompleted: recapYear = new Date().getFullYear()

    Connections {
        target: library
        // Listens synced from the phone show up at once.
        function onListensChanged() {
            root.refreshRecord()
        }
        function onListeningRecordLoaded(record) {
            root.listenTotals = record.totals
            const years = root.toArray(record.years)
            root.recapYears = years
            // Opens on the latest year with listens, and goes back to it when the one shown no longer has any.
            if (!root.recapDays && years.length > 0 && !years.includes(root.recapYear)) root.showYear(years[0])
            root.recap = record.recap
            root.recapSongs = root.toArray(root.recap.topSongs)
            root.recapArtists = root.toArray(root.recap.topArtists)
            root.recapAlbums = root.toArray(root.recap.topAlbums)
            root.recapGenres = root.toArray(root.recap.topGenres)
            root.recordReady = true
            root.playAskedRewind()
        }
    }

    Connections {
        target: root.appWindow
        function onRewindToOpenChanged() {
            root.playAskedRewind()
        }
    }

    function monthName(index) {
        return Qt.locale().standaloneMonthName(index, Locale.LongFormat)
    }

    onRecapYearChanged: {
        recapMonth = -1
        Qt.callLater(refreshRecord)
    }
    onRecapMonthChanged: Qt.callLater(refreshRecord)
    onRecapDaysChanged: Qt.callLater(refreshRecord)
    property string searchQuery: ""

    // Songs heard without a counted play rank by minutes only.
    readonly property var heardTracks: {
        const playCounts = listenTotals.playsByPath || {}
        const listened = listenTotals.msByPath || {}
        return (tracks || []).filter(track => track && track.filePath && (playCounts[track.filePath] || listened[track.filePath]))
            .map(track => ({ track: track, count: playCounts[track.filePath] || 0, ms: listened[track.filePath] || 0 }))
    }
    readonly property var playedTracks: {
        const rows = heardTracks.filter(row => row.count > 0)
        rows.sort((left, right) => right.count - left.count)
        rows.forEach((row, i) => { row.rank = i + 1 })
        return rows
    }
    readonly property var mostPlayed: (playedTracks || []).slice(0, 50)

    function rankedBy(rows) {
        return RecordPeriods.rankedBy(rows, rankByMinutes)
    }
    readonly property var rankedTracks: rankByMinutes ? rankedBy(heardTracks).map((row, i) => Object.assign({}, row, { rank: i + 1 }))
                                                      : playedTracks

    readonly property var recentListens: toArray(listenTotals.recent)
    readonly property int totalPlays: listenTotals.plays || 0
    readonly property int uniquePlayed: listenTotals.songCount || 0
    readonly property int totalDurationSeconds: Math.round((listenTotals.listenedMs || 0) / 1000)

    readonly property int libraryExploredPct: {
        const totalLib = (tracks || []).length
        return totalLib > 0 ? Math.min(100, Math.round(((playedTracks || []).length / totalLib) * 100)) : 0
    }

    readonly property string replayDepth: {
        return uniquePlayed > 0 ? (totalPlays / uniquePlayed).toFixed(1) : "0.0"
    }

    readonly property var spotlightTrack: mostPlayed.length > 0 ? mostPlayed[0] : null

    readonly property var allArtistRanks: {
        const counts = {}
        const listened = {}
        const sampleTracks = {}
        playedTracks.forEach(row => {
            const names = library.artistNames(row.track ? row.track.artist || "" : "")
            for (const artist of names.length > 0 ? names : ["Unknown Artist"]) {
                counts[artist] = (counts[artist] || 0) + row.count
                listened[artist] = (listened[artist] || 0) + row.ms
                if (!sampleTracks[artist] && row.track) sampleTracks[artist] = row.track
            }
        })
        return Object.keys(counts).map(artist => ({
            artist: artist,
            name: artist,
            count: counts[artist],
            ms: listened[artist],
            track: sampleTracks[artist] || ({})
        })).sort((left, right) => right.count - left.count)
    }
    readonly property var artistRanks: (allArtistRanks || []).slice(0, 30)

    readonly property var allAlbumRanks: {
        const groups = {}
        playedTracks.forEach(row => {
            if (!row.track) return
            const album = row.track.album ? row.track.album : "Unknown Album"
            const artist = row.track.albumArtist || row.track.artist || "Unknown Artist"
            const key = album + "\u0000" + artist
            if (!groups[key]) {
                groups[key] = {
                    album: album,
                    name: album,
                    artist: artist,
                    count: 0,
                    ms: 0,
                    track: row.track
                }
            }
            groups[key].count += row.count
            groups[key].ms += row.ms
        })
        return Object.values(groups).sort((left, right) => right.count - left.count)
    }
    readonly property var albumRanks: (allAlbumRanks || []).slice(0, 30)

    // Ranked from the whole log, so phone plays count and one genre spelled several ways is counted once.
    readonly property var genreRanks: {
        const ranked = toArray(listenTotals.topGenres).filter(genre => genre.name.toLowerCase() !== "unknown")
        const total = ranked.reduce((sum, genre) => sum + genre.plays, 0)
        return ranked.map(genre => ({
            genre: genre.name,
            count: genre.plays,
            percentage: total > 0 ? Math.max(1, Math.round(genre.plays / total * 100)) : 0
        }))
    }

    readonly property var genreColors: [
        root.appWindow.recordRed,
        "#F59E0B",
        "#10B981",
        "#06B6D4",
        "#EC4899",
        "#8B5CF6",
        "#C4C4C0"
    ]

    readonly property bool hasData: totalPlays > 0 || recentListens.length > 0

    readonly property var filteredTracks: {
        if (!searchQuery.trim()) return rankedTracks.slice(0, 50)
        const q = searchQuery.toLowerCase().trim()
        return rankedTracks.filter(r => {
            const title = (r.track && (r.track.title || r.track.fileName) || "").toLowerCase()
            const artist = (r.track && r.track.artist || "").toLowerCase()
            const album = (r.track && r.track.album || "").toLowerCase()
            return title.includes(q) || artist.includes(q) || album.includes(q)
        })
    }

    readonly property var filteredArtists: {
        if (!searchQuery.trim()) return rankedBy(allArtistRanks).slice(0, 30)
        const q = searchQuery.toLowerCase().trim()
        return rankedBy(allArtistRanks).filter(r => (r.artist || "").toLowerCase().includes(q))
    }

    readonly property var filteredAlbums: {
        if (!searchQuery.trim()) return rankedBy(allAlbumRanks).slice(0, 30)
        const q = searchQuery.toLowerCase().trim()
        return rankedBy(allAlbumRanks).filter(r => (r.album || "").toLowerCase().includes(q) || (r.artist || "").toLowerCase().includes(q))
    }

    readonly property var activeTabTracks: {
        if (root.currentTab === "recap") return root.recapSongs.map(row => row.track)
        if (root.currentTab === "artists") return root.filteredArtists.map(r => r.track).filter(t => t && t.filePath)
        if (root.currentTab === "albums") return root.filteredAlbums.map(r => r.track).filter(t => t && t.filePath)
        return root.filteredTracks.map(r => r.track).filter(t => t && t.filePath)
    }

    function milestoneCaption(milestone) {
        const amount = Number(milestone.threshold).toLocaleString(Qt.locale(), "f", 0)
        if (milestone.artist) return qsTr("%1 · %2 plays").arg(milestone.artist).arg(amount)
        return milestone.kind === "minutes" ? qsTr("%1 minutes").arg(amount) : qsTr("%1 plays").arg(amount)
    }

    // The period at the foot of a card: Rewind's shown, or the whole record's.
    function cardLabel(rewind) {
        if (!rewind) return RecordCards.label({})
        return recap.to ? RecordCards.label({ days: shownPeriod }) : RecordCards.label({ year: recap.year, month: recap.month })
    }

    // Every card of the period, as a show that plays them through or straight to picking one.
    function shareRecord(rewind, show) {
        if (rewind && !recapLoaded) return
        const record = rewind ? recap : listenTotals
        const period = !rewind ? { allTime: true } : recap.to ? { days: true } : { year: recap.year, month: recap.month }
        posterDialog.showCards(RecordCards.overview(cardLabel(rewind), record, period), {
            show: show,
            wall: Array.from(record.topAlbums || []).slice(0, 24).map(row => row.track),
            heading: rewind ? qsTr("Your %1,\nrewound.").arg(shownPeriod) : qsTr("Your whole record,\nrewound."),
            title: !rewind ? qsTr("Listening Record")
                 : shownIsYear ? qsTr("Rewind \u2019%1").arg(String(recap.year).slice(2))
                 : recap.to ? shownPeriod
                 : qsTr("Rewind \u00b7 %1 \u2019%2").arg(Qt.locale().standaloneMonthName(recap.month, Locale.ShortFormat))
                      .arg(String(recap.year).slice(2))
        })
    }

    // A top list as a card, "songs", "artists" or "albums", ranked either way as the page can be.
    function shareList(kind) {
        const rewind = currentTab === "recap"
        if (rewind && !recapLoaded) return
        const rows = rewind
            ? ({ songs: recapSongs, artists: recapArtists, albums: recapAlbums })[kind]
                .map(row => ({ name: row.name, track: row.track, plays: row.plays, ms: row.listenedMs }))
            : ({ songs: heardTracks, artists: allArtistRanks, albums: allAlbumRanks })[kind]
                .map(row => ({ name: row.name, track: row.track, plays: row.count, ms: row.ms }))
        const label = cardLabel(rewind)
        const totals = rewind ? recap : listenTotals
        posterDialog.showCards([RecordCards.list(label, kind, rows.filter(row => row.plays > 0).sort((left, right) => right.plays - left.plays), totals, false)], {
            minuteCards: [RecordCards.list(label, kind, RecordPeriods.rankedBy(rows, true), totals, true)],
            byMinutes: rankByMinutes,
            title: rewind ? shownPeriod : qsTr("Listening Record")
        })
    }

    // An artist's milestone plays their most played song; any other, the most played of all.
    function shareMilestone(label, milestone) {
        const name = (milestone.artist || "").toLowerCase()
        const artist = name ? allArtistRanks.find(row => row.name.toLowerCase() === name) : null
        const song = artist ? artist.track : mostPlayed.length > 0 ? mostPlayed[0].track : null
        posterDialog.showCards([RecordCards.milestone(label, milestone, song)], { title: qsTr("Milestone") })
    }

    // A Rewind asked for from Home plays once its year or month is worked out.
    function playAskedRewind() {
        const asked = appWindow.rewindToOpen
        if (!asked || !recordReady) return
        currentTab = "recap"
        if (recapYear !== asked.year || recapMonth !== asked.month || recapDays) {
            showYear(asked.year)
            recapMonth = asked.month
            return
        }
        if (!recapLoaded) return
        appWindow.rewindToOpen = null
        shareRecord(true, true)
    }

    function formatCount(count) {
        return qsTr("%n play(s)", "", count)
    }

    function formatDurationTotal(seconds) {
        if (!seconds || seconds <= 0) return qsTr("%1m").arg(0)
        const hrs = Math.floor(seconds / 3600)
        const mins = Math.floor((seconds % 3600) / 60)
        if (hrs > 0) {
            return qsTr("%1h %2m").arg(hrs).arg(String(mins).padStart(2, "0"))
        }
        return qsTr("%1m").arg(Math.max(1, mins))
    }

    component StatCard : Item {
        property string label: ""
        property string value: ""
        property string subtitle: ""

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: statColumn.implicitHeight

        Rectangle {
            width: 2
            height: parent.height
            radius: 1
            color: root.appWindow.borderVariant
        }

        ColumnLayout {
            id: statColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 16
            spacing: 4

            Label {
                Layout.fillWidth: true
                text: value
                color: root.appWindow.textPrimary
                font.family: root.appWindow.displayFont
                font.pixelSize: 22
                font.weight: Font.Bold
                elide: Text.ElideRight
            }

            Label {
                text: label
                color: root.appWindow.textSecondary
                font.family: root.appWindow.bodyFont
                font.pixelSize: 13
                font.weight: Font.Medium
            }

            Label {
                visible: subtitle.length > 0
                Layout.fillWidth: true
                text: subtitle
                color: root.appWindow.silverDim
                font.family: root.appWindow.bodyFont
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }
    }

    component RankedSongRow : RowLayout {
        id: rankedRow
        property var rowItem: null
        property int rankNumber: 1
        property string countText: ""

        readonly property var trackData: rowItem && rowItem.track ? rowItem.track : ({})

        Layout.fillWidth: true
        Layout.preferredHeight: 54
        implicitHeight: 54
        spacing: 10

        Label {
            text: rankNumber < 10 ? "0" + rankNumber : "" + rankNumber
            color: rankNumber <= 3 ? root.appWindow.recordRed : root.appWindow.silverDim
            font.family: root.appWindow.monoFont
            font.pixelSize: 12
            font.weight: rankNumber <= 3 ? Font.Bold : Font.Normal
            Layout.preferredWidth: 24
            horizontalAlignment: Text.AlignRight
        }

        SongRow {
            Layout.fillWidth: true
            track: rankedRow.trackData
            showPlayCount: rankedRow.countText.length === 0
            showAlbum: true
            onFavoriteClicked: root.appWindow.toggleFavorite(rankedRow.trackData.filePath)
            onClicked: root.appWindow.playTrack(rankedRow.trackData)
        }

        Label {
            visible: rankedRow.countText.length > 0
            Layout.preferredWidth: 60
            horizontalAlignment: Text.AlignRight
            text: rankedRow.countText
            color: root.appWindow.silverDim
            font.family: root.appWindow.monoFont
            font.pixelSize: 11
        }
    }

    // A listen from the log, with when it was.
    component ListenRow : RowLayout {
        id: listenRow
        property var listen: ({})
        property string whenText: ""

        Layout.fillWidth: true
        spacing: 10

        SongRow {
            Layout.fillWidth: true
            track: listenRow.listen.track
            showAlbum: true
            // A listen from the phone of a song not on this computer has no file to play or like.
            showHeart: !!listenRow.listen.track.filePath
            onFavoriteClicked: root.appWindow.toggleFavorite(listenRow.listen.track.filePath)
            onClicked: {
                const path = listenRow.listen.track.filePath
                const track = path ? root.appWindow.tracksForPaths([path])[0] : undefined
                if (track) root.appWindow.playTrack(track)
            }
        }

        Label {
            Layout.preferredWidth: 110
            horizontalAlignment: Text.AlignRight
            text: listenRow.whenText
            color: root.appWindow.silverDim
            font.family: root.appWindow.monoFont
            font.pixelSize: 11
        }
    }

    component ShareButton : PressDepthIconButton {
        boxSize: 30
        iconSize: 14
        iconName: "share-2"
        tint: root.appWindow.textSecondary
        tooltipText: qsTr("Share as an image")
    }

    // A section's heading with what it can do: share its list as a poster, or open all of it.
    component SectionHeading : RowLayout {
        id: heading
        property string title: ""
        property string subtitle: ""
        property bool shareable: false
        property int seeAllCount: 0
        signal shareClicked()
        signal seeAllClicked()

        Layout.fillWidth: true
        spacing: 12

        RecapHeading {
            Layout.fillWidth: true
            title: heading.title
            subtitle: heading.subtitle
        }

        ShareButton {
            visible: heading.shareable
            Layout.alignment: Qt.AlignVCenter
            onClicked: heading.shareClicked()
        }

        SeeAllLink {
            visible: heading.seeAllCount > 0
            Layout.alignment: Qt.AlignVCenter
            count: heading.seeAllCount
            onClicked: heading.seeAllClicked()
        }
    }

    // Listening time by hour of the day, with the busiest hour named and lit.
    component HourChart : ColumnLayout {
        id: hourChart
        property var hours: []
        readonly property real peak: Math.max(1, ...hours)
        readonly property int peakHour: hours.indexOf(Math.max(...hours))

        Layout.fillWidth: true
        spacing: 10

        Label {
            text: qsTr("Mostly around %1").arg(RecordCards.hourText(hourChart.peakHour))
            color: root.appWindow.textPrimary
            font.family: root.appWindow.bodyFont
            font.pixelSize: 14
        }

        Row {
            id: hourBars
            Layout.fillWidth: true
            Layout.preferredHeight: 96
            spacing: 3

            Repeater {
                model: hourChart.hours

                Item {
                    id: hourBar
                    required property var modelData
                    required property int index
                    width: (hourBars.width - 23 * hourBars.spacing) / 24
                    height: hourBars.height

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: Math.max(2, hourBar.height * hourBar.modelData / hourChart.peak * root.rise(hourBar.index, 24))
                        radius: 2
                        color: hourBar.index === hourChart.peakHour ? root.appWindow.recordRed
                             : Qt.alpha(root.appWindow.silverDim, 0.5)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 0

            Repeater {
                model: [0, 6, 12, 18]

                Label {
                    required property int modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: RecordCards.hourText(modelData)
                    color: root.appWindow.silverDim
                    font.family: root.appWindow.bodyFont
                    font.pixelSize: 11
                }
            }
        }
    }

    // A record's latest milestones, each opening its poster, and the way to the milestones page.
    component MilestonesSection : ColumnLayout {
        id: milestonesSection
        property var milestones: []
        property var totals: null
        property string period: ""
        property string cardLabel: ""
        readonly property var latest: milestones.slice().sort((a, b) => b.at - a.at).slice(0, 6)

        Layout.fillWidth: true
        visible: milestones.length > 0
        spacing: 12

        SectionHeading {
            title: qsTr("Milestones")
            subtitle: qsTr("%n reached", "", milestonesSection.milestones.length)
            seeAllCount: milestonesSection.milestones.length
            onSeeAllClicked: root.milestonesView = {
                period: milestonesSection.period,
                milestones: milestonesSection.milestones,
                totals: milestonesSection.totals,
                cardLabel: milestonesSection.cardLabel
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 16

            Repeater {
                model: milestonesSection.latest

                CardBase {
                    id: milestoneCard
                    required property var modelData
                    width: 140
                    height: 170
                    accessibleName: milestoneCaption.text
                    onClicked: root.shareMilestone(milestonesSection.cardLabel, modelData)

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 6

                        MilestoneRecord {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: 96
                            Layout.preferredHeight: 96
                            threshold: milestoneCard.modelData.threshold
                            artist: milestoneCard.modelData.artist || ""
                        }

                        Label {
                            id: milestoneCaption
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: root.milestoneCaption(milestoneCard.modelData)
                            color: milestoneCard.highlighted ? root.appWindow.recordRedHover : root.appWindow.textPrimary
                            font.family: root.appWindow.displayFont
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: new Date(milestoneCard.modelData.at).toLocaleDateString(Qt.locale(), "d MMM yyyy")
                            color: root.appWindow.textSecondary
                            font.family: root.appWindow.monoFont
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }
    }

    component RecapHeading : ColumnLayout {
        property string title: ""
        property string subtitle: ""

        spacing: 2

        Label {
            text: title
            color: root.appWindow.textPrimary
            font.family: root.appWindow.displayFont
            font.pixelSize: 18
            font.weight: Font.Bold
            font.letterSpacing: -0.2
        }

        Label {
            text: subtitle
            color: root.appWindow.textSecondary
            font.family: root.appWindow.bodyFont
            font.pixelSize: 12
        }
    }

    EmptyState {
        anchors.centerIn: parent
        visible: root.recordReady && !root.hasData
        opacity: root.appear
        catImage: "qrc:/qt/qml/CassetteCat/assets/06-calico-player.png"
        title: qsTr("No listening history yet")
        subtitle: qsTr("Play songs most of the way through to record your listening stats and build your personal record")
        actionLabel: qsTr("Import listening history")
        onActionClicked: importDialog.open()
    }

    LoadingBar {
        anchors.fill: parent
        visible: library.importingHistory
    }

    RecordLoading {
        anchors.centerIn: parent
        // Drawn at 560 wide and scaled, so it keeps its proportions and fills more of a large window.
        width: 560
        scale: Math.max(0.5, Math.min((root.width - 56) / width, (root.height - 48) / height, 1.6))
        visible: !root.recordReady
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: root.hasData
        opacity: root.appear

        PageToolbar {
            tabs: [
                { id: "overview", label: qsTr("Overview") },
                { id: "tracks", label: qsTr("Songs") },
                { id: "artists", label: qsTr("Artists") },
                { id: "albums", label: qsTr("Albums") },
                { id: "recap", label: qsTr("Rewind") }
            ]
            current: root.currentTab
            onSelected: id => {
                root.currentTab = id
                root.searchQuery = ""
            }

            Row {
                spacing: 8
                Layout.alignment: Qt.AlignVCenter

                PressDepthIconButton {
                    readonly property bool rewind: root.currentTab === "recap"
                    // The whole record plays through as a show too, from the Overview.
                    visible: rewind ? root.recapPlayable
                                    : root.currentTab === "overview" && root.totalPlays > 0 && (root.listenTotals.listenedMs || 0) >= 60 * 60000
                    boxSize: 34
                    iconSize: 16
                    iconName: "play"
                    tint: root.appWindow.recordRedHover
                    tooltipText: !rewind ? qsTr("Play your whole record")
                               : qsTr("Play your %1 Rewind").arg(root.shownIsYear ? root.recap.year : root.monthName(root.recap.month))
                    onClicked: root.shareRecord(rewind, true)
                }

                PressDepthIconButton {
                    visible: root.currentTab !== "recap" || root.recapHasPlays
                    boxSize: 34
                    iconSize: 16
                    iconName: "share-2"
                    tint: root.appWindow.textPrimary
                    tooltipText: qsTr("Share as an image")
                    enabled: root.currentTab === "recap" ? root.recapLoaded : root.totalPlays > 0
                    onClicked: root.shareRecord(root.currentTab === "recap", false)
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: "play"
                    tint: root.appWindow.recordRedHover
                    tooltipText: qsTr("Play all")
                    enabled: root.activeTabTracks.length > 0
                    onClicked: {
                        const tracksToPlay = root.activeTabTracks
                        if (tracksToPlay.length > 0) {
                            root.appWindow.startPlayback(tracksToPlay, 0, false)
                        }
                    }
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: "shuffle"
                    tint: root.appWindow.textPrimary
                    tooltipText: qsTr("Shuffle")
                    enabled: root.activeTabTracks.length > 0
                    onClicked: {
                        const tracksToShuffle = root.activeTabTracks
                        if (tracksToShuffle.length > 0) {
                            root.appWindow.shufflePlayback(tracksToShuffle)
                        }
                    }
                }

                ExpandableSearchBar {
                    id: recordSearchBar
                    boxSize: 34
                    iconSize: 16
                    expandedWidth: 180
                    placeholder: root.currentTab === "artists" ? qsTr("Search artists...") : root.currentTab === "albums" ? qsTr("Search albums...") : qsTr("Search record...")
                    text: root.searchQuery
                    onTextChanged: root.searchQuery = text
                    onCleared: root.searchQuery = ""
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: "list-music"
                    tint: root.appWindow.textPrimary
                    tooltipText: qsTr("Save as playlist")
                    enabled: root.activeTabTracks.length > 0
                    opacity: root.activeTabTracks.length > 0 ? 1.0 : 0.45
                    onClicked: {
                        const tracksToSave = root.activeTabTracks
                        if (tracksToSave.length === 0) return
                        root.appWindow.createPlaylist(qsTr("Listening Record"), tracksToSave)
                        root.appWindow.playlistStatus = qsTr("Listening Record playlist saved")
                    }
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: "folder-input"
                    tint: root.appWindow.textPrimary
                    tooltipText: qsTr("Import listening history")
                    enabled: !library.importingHistory
                    onClicked: importDialog.open()
                }

                PressDepthIconButton {
                    visible: phoneRemote.enabled
                    boxSize: 34
                    iconSize: 16
                    iconName: "refresh-cw"
                    tint: root.appWindow.textPrimary
                    tooltipText: qsTr("Sync with your phone")
                    onClicked: {
                        phoneRemote.requestSync()
                        root.appWindow.playlistStatus = qsTr("Your phone will sync the next time it connects")
                    }
                }

            }
        }

        Row {
            visible: ["tracks", "artists", "albums"].includes(root.currentTab)
            Layout.leftMargin: 28
            Layout.bottomMargin: 10
            spacing: 8

            FilterChip {
                text: qsTr("Plays")
                selected: !root.rankByMinutes
                onClicked: root.rankByMinutes = false
            }

            FilterChip {
                text: qsTr("Minutes")
                selected: root.rankByMinutes
                onClicked: root.rankByMinutes = true
            }
        }

        StackLayout {
            id: recordStack
            transform: Translate { id: tabShift }
            onCurrentIndexChanged: tabEnter.restart()

            EnterAnimation {
                id: tabEnter
                target: recordStack
                shift: tabShift
                distance: 6
                duration: UiConstants.durationFast
            }

            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: ["overview", "tracks", "artists", "albums", "recap"].indexOf(root.currentTab)

            AppFlickable {
                id: overviewScroll
                readonly property real availableWidth: width
                clip: true
                flickableDirection: Flickable.VerticalFlick
                ScrollBar.vertical: AutoHideScrollBar {}
                contentWidth: availableWidth
                contentHeight: overviewCol.implicitHeight + 48

                ColumnLayout {
                    id: overviewCol
                    x: 28
                    y: 8
                    width: Math.max(100, overviewScroll.availableWidth - 56)
                    spacing: 28

                    Rectangle {
                        id: heroCard
                        Layout.fillWidth: true
                        height: 155
                        radius: 12
                        color: root.appWindow.surfaceCard
                        border.width: 1
                        border.color: heroCardMouse.containsMouse ? root.appWindow.borderVariant : root.appWindow.borderSubtle
                        visible: root.spotlightTrack !== null
                        layer.enabled: true
                        layer.effect: MultiEffect {
                            maskEnabled: true
                            maskSource: heroMask
                        }

                        Item {
                            id: heroMask
                            anchors.fill: parent
                            layer.enabled: true
                            visible: false
                            Rectangle {
                                anchors.fill: parent
                                radius: root.appWindow.albumArtRadius
                                color: "white"
                            }
                        }

                        Cover {
                            anchors.fill: parent
                            track: root.spotlightTrack ? root.spotlightTrack.track : ({})
                            radius: root.appWindow.albumArtRadius
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: root.appWindow.albumArtRadius
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: Qt.alpha(surfaceBase, 0.31) }
                                GradientStop { position: 0.4; color: Qt.alpha(surfaceBase, 0.72) }
                                GradientStop { position: 1.0; color: Qt.alpha(surfaceBase, 0.95) }
                            }
                        }

                        Item {
                            anchors.fill: parent
                            anchors.margins: 16
                            z: 2

                            RowLayout {
                                anchors.fill: parent
                                spacing: 16

                                Cover {
                                    Layout.preferredWidth: 120
                                    Layout.preferredHeight: 120
                                    track: root.spotlightTrack ? root.spotlightTrack.track : ({})
                                    radius: root.appWindow.albumArtRadius === 0 ? 0 : (root.appWindow.albumArtRadius <= 8 ? 6 : 10)
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Label {
                                        text: qsTr("ALL-TIME #1 TRACK")
                                        color: root.appWindow.recordRed
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                        font.letterSpacing: 0.8
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: root.spotlightTrack && root.spotlightTrack.track ? (root.spotlightTrack.track.title || root.spotlightTrack.track.fileName || qsTr("Untitled Track")) : ""
                                        color: root.appWindow.textPrimary
                                        font.family: root.appWindow.displayFont
                                        font.pixelSize: 20
                                        font.weight: Font.Bold
                                        font.letterSpacing: -0.3
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: {
                                            if (!root.spotlightTrack || !root.spotlightTrack.track) return ""
                                            const art = root.spotlightTrack.track.artist || "Unknown Artist"
                                            const alb = root.spotlightTrack.track.album || ""
                                            return alb.length > 0 ? (art + " • " + alb) : art
                                        }
                                        color: root.appWindow.textSecondary
                                        font.family: root.appWindow.bodyFont
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }

                                    Label {
                                        Layout.topMargin: 2
                                        text: {
                                            if (!root.spotlightTrack || !root.spotlightTrack.track) return ""
                                            const sec = (root.spotlightTrack.track.durationSeconds || 180) * root.spotlightTrack.count
                                            return root.formatCount(root.spotlightTrack.count) + " • " + qsTr("%1 on repeat").arg(root.formatDurationTotal(sec))
                                        }
                                        color: root.appWindow.silverDim
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 11
                                    }
                                }

                                RowLayout {
                                    spacing: 10
                                    Layout.alignment: Qt.AlignVCenter

                                    TransportButton {
                                        buttonSize: 42
                                        iconName: "play"
                                        accented: true
                                        iconColor: root.appWindow.recordRed
                                        tooltipText: qsTr("Play #1 Track")
                                        onClicked: {
                                            if (root.spotlightTrack && root.spotlightTrack.track) {
                                                root.appWindow.playTrack(root.spotlightTrack.track)
                                            }
                                        }
                                    }

                                    TransportButton {
                                        buttonSize: 42
                                        iconName: "shuffle"
                                        iconColor: root.appWindow.textPrimary
                                        tooltipText: qsTr("Shuffle Heavy Rotation")
                                        onClicked: {
                                            if (root.mostPlayed.length > 0) {
                                                root.appWindow.shufflePlayback(root.mostPlayed.map(r => r.track))
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        MouseArea {
                            id: heroCardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            z: 1
                            onClicked: {
                                if (root.spotlightTrack && root.spotlightTrack.track) {
                                    root.appWindow.playTrack(root.spotlightTrack.track)
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 24

                        StatCard {
                            label: qsTr("Listening Time")
                            value: root.formatDurationTotal(root.totalDurationSeconds)
                            subtitle: (listenTotals.listenedMs || 0) > 0 && listenTotals.listenedMs < 60000
                                      ? qsTr("Under a minute of listening") : qsTr("every minute you listened")
                        }

                        StatCard {
                            label: qsTr("Total Plays")
                            value: "" + root.totalPlays
                            subtitle: qsTr("%n qualified listen(s)", "", root.totalPlays)
                        }

                        StatCard {
                            label: qsTr("Library Explored")
                            value: root.libraryExploredPct + "%"
                            subtitle: qsTr("%1 of %n song(s)", "", root.tracks ? root.tracks.length : 0).arg(root.playedTracks ? root.playedTracks.length : 0)
                        }

                        StatCard {
                            label: qsTr("Replay Depth")
                            value: root.replayDepth + "x"
                            subtitle: qsTr("avg plays per song")
                        }

                        StatCard {
                            label: qsTr("Current Streak")
                            value: qsTr("%n day(s)", "", root.listenTotals.currentStreak || 0)
                            subtitle: qsTr("longest %n day(s)", "", root.listenTotals.longestStreak || 0)
                        }
                    }

                    ColumnLayout {
                        id: weekSection
                        readonly property var weekSongs: root.toArray(root.listenTotals.thisWeek)
                        Layout.fillWidth: true
                        visible: weekSongs.length > 0
                        spacing: 4

                        SectionHeading {
                            Layout.bottomMargin: 8
                            title: qsTr("This Week")
                            subtitle: root.weekOfText
                            shareable: true
                            onShareClicked: posterDialog.showCards([RecordCards.week(root.weekOfText, weekSection.weekSongs)],
                                                                   { title: qsTr("This Week") })
                        }

                        Repeater {
                            model: weekSection.weekSongs

                            RankedSongRow {
                                required property var modelData
                                required property int index
                                rowItem: modelData
                                rankNumber: index + 1
                                countText: root.formatCount(modelData.plays)
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: root.artistRanks.length > 0

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ColumnLayout {
                                spacing: 2

                                Label {
                                    text: qsTr("Top Artists")
                                    color: root.appWindow.textPrimary
                                    font.family: root.appWindow.displayFont
                                    font.pixelSize: 18
                                    font.weight: Font.Bold
                                    font.letterSpacing: -0.2
                                }

                                Label {
                                    text: qsTr("Your most played musical artists")
                                    color: root.appWindow.textSecondary
                                    font.family: root.appWindow.bodyFont
                                    font.pixelSize: 12
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                            }

                            ShareButton {
                                Layout.alignment: Qt.AlignVCenter
                                onClicked: root.shareList("artists")
                            }

                            SeeAllLink {
                                visible: root.artistRanks.length > 5
                                Layout.alignment: Qt.AlignVCenter
                                count: root.artistRanks.length
                                onClicked: root.currentTab = "artists"
                            }
                        }

                        AppListView {
                            Layout.fillWidth: true
                            height: 200
                            orientation: ListView.Horizontal
                            spacing: 16
                            clip: false
                            reuseItems: true
                            model: root.artistRanks.slice(0, 10)
                            delegate: ArtistCard {
                                name: modelData.artist
                                count: modelData.count
                                subtitle: qsTr("%n play(s)", "", modelData.count)
                                track: modelData.track
                                cardWidth: 148
                                cardHeight: 200
                                onClicked: root.appWindow.openCatalogDetail("artist", modelData.artist, modelData.track)
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: root.albumRanks.length > 0

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ColumnLayout {
                                spacing: 2

                                Label {
                                    text: qsTr("Top Albums")
                                    color: root.appWindow.textPrimary
                                    font.family: root.appWindow.displayFont
                                    font.pixelSize: 18
                                    font.weight: Font.Bold
                                    font.letterSpacing: -0.2
                                }

                                Label {
                                    text: qsTr("Your highest rotation records")
                                    color: root.appWindow.textSecondary
                                    font.family: root.appWindow.bodyFont
                                    font.pixelSize: 12
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                            }

                            ShareButton {
                                Layout.alignment: Qt.AlignVCenter
                                onClicked: root.shareList("albums")
                            }

                            SeeAllLink {
                                visible: root.albumRanks.length > 5
                                Layout.alignment: Qt.AlignVCenter
                                count: root.albumRanks.length
                                onClicked: root.currentTab = "albums"
                            }
                        }

                        AppListView {
                            Layout.fillWidth: true
                            height: 205
                            orientation: ListView.Horizontal
                            spacing: 16
                            clip: false
                            reuseItems: true
                            model: root.albumRanks.slice(0, 10)
                            delegate: AlbumCard {
                                name: modelData.album
                                artist: modelData.artist
                                count: modelData.count
                                subtitle: (modelData.artist ? (modelData.artist + " • ") : "") + qsTr("%n play(s)", "", modelData.count)
                                track: modelData.track
                                cardWidth: 140
                                cardHeight: 205
                                onClicked: root.appWindow.openCatalogDetail("album", modelData.album, modelData.track)
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: root.genreRanks.length > 0

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                text: qsTr("Taste Profile")
                                color: root.appWindow.textPrimary
                                font.family: root.appWindow.displayFont
                                font.pixelSize: 18
                                font.weight: Font.Bold
                                font.letterSpacing: -0.2
                            }

                            Label {
                                text: qsTr("Top genres across qualified playback")
                                color: root.appWindow.textSecondary
                                font.family: root.appWindow.bodyFont
                                font.pixelSize: 12
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: tasteCol.implicitHeight + 24
                            radius: 12
                            color: root.appWindow.surfaceCard
                            border.width: 1
                            border.color: root.appWindow.borderSubtle

                            ColumnLayout {
                                id: tasteCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 12

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 6
                                    radius: 3
                                    color: root.appWindow.surfaceElevated
                                    clip: true

                                    Row {
                                        anchors.fill: parent
                                        spacing: 1

                                        Repeater {
                                            model: root.genreRanks
                                            delegate: Rectangle {
                                                height: parent.height
                                                width: Math.max(4, Math.round(tasteCol.width * (modelData.percentage / 100)))
                                                color: root.genreColors[index % root.genreColors.length]
                                            }
                                        }
                                    }
                                }

                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Repeater {
                                        model: root.genreRanks
                                        delegate: Rectangle {
                                            height: 24
                                            width: genreRow.implicitWidth + 16
                                            radius: 12
                                            color: root.appWindow.surfaceTag
                                            border.width: 1
                                            border.color: root.appWindow.borderSubtle

                                            RowLayout {
                                                id: genreRow
                                                anchors.centerIn: parent
                                                spacing: 6

                                                Rectangle {
                                                    Layout.preferredWidth: 6
                                                    Layout.preferredHeight: 6
                                                    radius: 3
                                                    color: root.genreColors[index % root.genreColors.length]
                                                }

                                                Label {
                                                    text: modelData.genre
                                                    color: root.appWindow.textPrimary
                                                    font.family: root.appWindow.displayFont
                                                    font.pixelSize: 12
                                                    font.weight: Font.DemiBold
                                                }

                                                Label {
                                                    text: modelData.percentage + "%"
                                                    color: root.appWindow.silverDim
                                                    font.family: root.appWindow.monoFont
                                                    font.pixelSize: 10
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        visible: root.mostPlayed.length > 0

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ColumnLayout {
                                spacing: 2

                                Label {
                                    text: qsTr("Heavy Rotation")
                                    color: root.appWindow.textPrimary
                                    font.family: root.appWindow.displayFont
                                    font.pixelSize: 18
                                    font.weight: Font.Bold
                                    font.letterSpacing: -0.2
                                }

                                Label {
                                    text: qsTr("Your top tracks in highest rotation")
                                    color: root.appWindow.textSecondary
                                    font.family: root.appWindow.bodyFont
                                    font.pixelSize: 12
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                            }

                            ShareButton {
                                Layout.alignment: Qt.AlignVCenter
                                onClicked: root.shareList("songs")
                            }

                            SeeAllLink {
                                visible: root.mostPlayed.length > 5
                                Layout.alignment: Qt.AlignVCenter
                                count: root.mostPlayed.length
                                onClicked: {
                                    root.rankByMinutes = false
                                    root.currentTab = "tracks"
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Repeater {
                                model: root.mostPlayed.slice(0, 5)
                                delegate: RankedSongRow {
                                    rowItem: modelData
                                    rankNumber: index + 1
                                }
                            }
                        }
                    }

                    MilestonesSection {
                        milestones: root.toArray(root.listenTotals.milestones)
                        totals: ({ minutes: Math.floor((root.listenTotals.listenedMs || 0) / 60000), plays: root.totalPlays })
                        period: qsTr("All time")
                        cardLabel: root.cardLabel(false)
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: root.toArray(root.listenTotals.hourlyMs).some(ms => ms > 0)
                        spacing: 12

                        RecapHeading {
                            title: qsTr("When You Listen")
                            subtitle: qsTr("Your listening by hour of the day")
                        }

                        HourChart {
                            hours: root.toArray(root.listenTotals.hourlyMs)
                        }
                    }

                    // Last and folded away, as it's the record's raw log rather than a summary of it.
                    ColumnLayout {
                        id: recentSection
                        property bool open: false
                        Layout.fillWidth: true
                        visible: root.recentListens.length > 0
                        spacing: 4

                        ButtonBase {
                            Layout.fillWidth: true
                            implicitHeight: 32
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Recently played")
                            onClicked: recentSection.open = !recentSection.open

                            RowLayout {
                                anchors.fill: parent
                                spacing: 8

                                OverlineLabel {
                                    Layout.fillWidth: true
                                    text: qsTr("Recently played")
                                    color: root.appWindow.textSecondary
                                }

                                LucideIcon {
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    icon: "chevron-down"
                                    color: root.appWindow.textSecondary
                                    rotation: recentSection.open ? 180 : 0
                                    Behavior on rotation { NumberAnimation { duration: UiConstants.durationFast } }
                                }
                            }
                        }

                        Repeater {
                            model: recentSection.open ? root.recentListens : []

                            ListenRow {
                                required property var modelData
                                listen: modelData
                                whenText: root.agoText(modelData.at)
                            }
                        }

                        SeeAllLink {
                            visible: recentSection.open
                            Layout.topMargin: 6
                            text: qsTr("See all")
                            onClicked: root.historyOpen = true
                        }
                    }
                }
            }

            Item {
                AppListView {
                    id: topTracksListView
                    anchors.fill: parent
                    anchors.leftMargin: 24
                    anchors.rightMargin: 24
                    clip: true
                    model: root.filteredTracks
                    spacing: 4
                    reuseItems: true
                    ScrollBar.vertical: AutoHideScrollBar {}

                    delegate: RankedSongRow {
                        width: topTracksListView.width
                        rowItem: modelData
                        rankNumber: (modelData && modelData.rank !== undefined) ? modelData.rank : (index + 1)
                        countText: root.rankByMinutes ? root.minutesText(modelData.ms) : ""
                    }
                }

                EmptyState {
                    anchors.fill: parent
                    visible: root.filteredTracks.length === 0
                    catImage: "qrc:/qt/qml/CassetteCat/assets/01-orange-headphones.png"
                    title: root.searchQuery.trim().length > 0 ? qsTr("No Tracks Found") : qsTr("No Plays Recorded")
                    subtitle: root.searchQuery.trim().length > 0 ? qsTr("No tracks match \"%1\"").arg(root.searchQuery) : qsTr("Play songs most of the way through to record your top tracks")
                    actionLabel: root.searchQuery.trim().length > 0 ? qsTr("Clear Search") : qsTr("Explore Library")
                    onActionClicked: {
                        if (root.searchQuery.trim().length > 0) root.searchQuery = ""
                        else root.appWindow.page = "library"
                    }
                }
            }

            Item {
                AppGridView {
                    id: artistGrid
                    anchors.fill: parent
                    anchors.leftMargin: 24
                    anchors.rightMargin: 8
                    bottomMargin: 32
                    clip: true
                    model: root.filteredArtists
                    readonly property int cols: Math.max(2, Math.floor((width - 8) / 190))
                    cellWidth: Math.floor((width - 8) / cols)
                    cellHeight: 245
                    reuseItems: true
                    ScrollBar.vertical: AutoHideScrollBar {}

                    delegate: Item {
                        width: artistGrid.cellWidth
                        height: 235

                        ArtistCard {
                            anchors.centerIn: parent
                            cardWidth: parent.width - 16
                            cardHeight: 225
                            name: modelData.artist
                            count: modelData.count
                            subtitle: root.rankByMinutes ? root.minutesText(modelData.ms) : qsTr("%n play(s)", "", modelData.count)
                            track: modelData.track
                            onClicked: root.appWindow.openCatalogDetail("artist", modelData.artist, modelData.track)
                        }
                    }
                }

                EmptyState {
                    anchors.fill: parent
                    visible: root.filteredArtists.length === 0
                    catImage: "qrc:/qt/qml/CassetteCat/assets/04-gray-dancing-headphones.png"
                    title: root.searchQuery.trim().length > 0 ? qsTr("No Artists Found") : qsTr("No Artists Recorded")
                    subtitle: root.searchQuery.trim().length > 0 ? qsTr("No artists match \"%1\"").arg(root.searchQuery) : qsTr("Artists with qualified plays will appear here")
                    actionLabel: root.searchQuery.trim().length > 0 ? qsTr("Clear Search") : qsTr("Explore Library")
                    onActionClicked: {
                        if (root.searchQuery.trim().length > 0) root.searchQuery = ""
                        else root.appWindow.page = "library"
                    }
                }
            }

            Item {
                AppGridView {
                    id: albumGrid
                    anchors.fill: parent
                    anchors.leftMargin: 24
                    anchors.rightMargin: 8
                    bottomMargin: 32
                    clip: true
                    model: root.filteredAlbums
                    readonly property int cols: Math.max(2, Math.floor((width - 8) / 195))
                    cellWidth: Math.floor((width - 8) / cols)
                    cellHeight: 255
                    reuseItems: true
                    ScrollBar.vertical: AutoHideScrollBar {}

                    delegate: Item {
                        width: albumGrid.cellWidth
                        height: 245

                        AlbumCard {
                            anchors.centerIn: parent
                            cardWidth: parent.width - 16
                            cardHeight: 235
                            name: modelData.album
                            artist: modelData.artist
                            count: modelData.count
                            subtitle: (modelData.artist ? (modelData.artist + " • ") : "")
                                      + (root.rankByMinutes ? root.minutesText(modelData.ms) : qsTr("%n play(s)", "", modelData.count))
                            track: modelData.track
                            onClicked: root.appWindow.openCatalogDetail("album", modelData.album, modelData.track)
                        }
                    }
                }

                EmptyState {
                    anchors.fill: parent
                    visible: root.filteredAlbums.length === 0
                    catImage: "qrc:/qt/qml/CassetteCat/assets/01-orange-headphones.png"
                    title: root.searchQuery.trim().length > 0 ? qsTr("No Albums Found") : qsTr("No Albums Recorded")
                    subtitle: root.searchQuery.trim().length > 0 ? qsTr("No albums match \"%1\"").arg(root.searchQuery) : qsTr("Albums with qualified plays will appear here")
                    actionLabel: root.searchQuery.trim().length > 0 ? qsTr("Clear Search") : qsTr("Explore Library")
                    onActionClicked: {
                        if (root.searchQuery.trim().length > 0) root.searchQuery = ""
                        else root.appWindow.page = "library"
                    }
                }
            }

            AppFlickable {
                id: recapScroll
                clip: true
                flickableDirection: Flickable.VerticalFlick
                ScrollBar.vertical: AutoHideScrollBar {}
                contentWidth: width
                contentHeight: recapCol.implicitHeight + 48

                ColumnLayout {
                    id: recapCol
                    x: 28
                    y: 8
                    width: Math.max(100, recapScroll.width - 56)
                    spacing: 28

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        // The choices follow a click at once; the record under them follows once it's worked out.
                        RowLayout {
                            id: yearStepper
                            readonly property var steps: RecordPeriods.yearSteps(root.recapYears, root.recapYear, !!root.recapDays)
                            readonly property var older: steps.older
                            readonly property var newer: steps.newer
                            Layout.fillWidth: true
                            spacing: 4

                            PressDepthIconButton {
                                boxSize: 32
                                iconSize: 16
                                iconName: "chevron-left"
                                tint: root.appWindow.textSecondary
                                enabled: yearStepper.older !== undefined
                                opacity: enabled ? 1 : 0.3
                                tooltipText: enabled ? qsTr("Show %1").arg(yearStepper.older) : ""
                                onClicked: root.showYear(yearStepper.older)
                            }

                            Label {
                                Layout.minimumWidth: 64
                                horizontalAlignment: Text.AlignHCenter
                                text: root.recapDays ? root.daysLabel(root.recapDays) : "" + root.recapYear
                                color: root.appWindow.textPrimary
                                font.family: root.appWindow.monoFont
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                            }

                            PressDepthIconButton {
                                boxSize: 32
                                iconSize: 16
                                iconName: "chevron-right"
                                tint: root.appWindow.textSecondary
                                enabled: yearStepper.newer !== undefined
                                opacity: enabled ? 1 : 0.3
                                tooltipText: enabled ? qsTr("Show %1").arg(yearStepper.newer) : ""
                                onClicked: root.showYear(yearStepper.newer)
                            }

                            Item { Layout.fillWidth: true }

                            ShareButton {
                                visible: root.recapHasPlays && root.recapIsYear
                                Layout.alignment: Qt.AlignVCenter
                                tooltipText: qsTr("Share top songs by month")
                                onClicked: posterDialog.showCards([RecordCards.months(root.cardLabel(true), root.recap)],
                                                                  { title: root.shownPeriod })
                            }

                            PressDepthIconButton {
                                boxSize: 30
                                iconSize: 14
                                iconName: "calendar-days"
                                tint: root.recapDays ? root.appWindow.recordRed : root.appWindow.textSecondary
                                tooltipText: qsTr("Pick dates")
                                onClicked: datePicker.openFor(root.recapDays, root.recapYear)
                            }
                        }

                        PageTabs {
                            visible: !root.recapDays
                            Layout.leftMargin: 8
                            spacing: 18
                            tabs: [{ id: "-1", label: "" + root.recapYear }].concat(
                                root.toArray((root.listenTotals.monthsByYear || {})["" + root.recapYear]).map(month => ({
                                    id: "" + month, label: Qt.locale().standaloneMonthName(month, Locale.ShortFormat)
                                })))
                            current: "" + root.recapMonth
                            onSelected: id => root.recapMonth = Number(id)
                        }

                        Label {
                            visible: root.recapHasPlays
                            readonly property var since: new Date(root.recap.firstListen || 0)
                            Layout.topMargin: 4
                            text: qsTr("Since %1").arg(since.toLocaleDateString(Qt.locale(),
                                since.getFullYear() === new Date().getFullYear() ? "d MMMM" : "d MMMM yyyy"))
                            color: root.appWindow.textSecondary
                            font.family: root.appWindow.bodyFont
                            font.pixelSize: 13
                        }
                    }

                    EmptyState {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 320
                        visible: !root.recapHasPlays
                        catImage: "qrc:/qt/qml/CassetteCat/assets/06-calico-player.png"
                        title: qsTr("Nothing recorded for %1 yet").arg(root.shownPeriod)
                        subtitle: qsTr("Songs you play most of the way through are counted here, with the date you played them")
                    }

                    RowLayout {
                        visible: root.recapHasPlays
                        Layout.fillWidth: true
                        spacing: 40

                        ColumnLayout {
                            Layout.alignment: Qt.AlignBottom
                            spacing: 2

                            Item {
                                id: bigCounter
                                readonly property int minutes: Math.floor((root.recap.listenedMs || 0) / 60000)
                                implicitWidth: counterRow.implicitWidth
                                implicitHeight: counterRow.implicitHeight

                                Accessible.role: Accessible.Button
                                Accessible.name: root.formatDurationTotal(minutes * 60)
                                Accessible.description: root.counterInMinutes ? qsTr("Show in hours") : qsTr("Show in minutes")
                                Accessible.onPressAction: root.counterInMinutes = !root.counterInMinutes

                                Row {
                                    id: counterRow
                                    spacing: 6

                                    TapeCounter {
                                        value: root.counterInMinutes ? bigCounter.minutes : Math.floor(bigCounter.minutes / 60)
                                        large: true
                                        entry: root.entry
                                    }

                                    Label {
                                        anchors.bottom: parent.bottom
                                        text: root.counterInMinutes ? qsTr("MIN") : qsTr("H")
                                        color: root.appWindow.textSecondary
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 15
                                        font.weight: Font.DemiBold
                                    }

                                    TapeCounter {
                                        visible: !root.counterInMinutes
                                        value: bigCounter.minutes % 60
                                        large: true
                                        entry: root.entry
                                    }

                                    Label {
                                        visible: !root.counterInMinutes
                                        anchors.bottom: parent.bottom
                                        text: qsTr("M")
                                        color: root.appWindow.textSecondary
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 15
                                        font.weight: Font.DemiBold
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.counterInMinutes = !root.counterInMinutes
                                }
                            }

                            Label {
                                text: qsTr("of listening")
                                color: root.appWindow.textSecondary
                                font.family: root.appWindow.bodyFont
                                font.pixelSize: 15
                            }

                            Label {
                                Layout.topMargin: 10
                                text: root.formatCount(root.recap.plays || 0) + "  \u2022  "
                                      + qsTr("%n song(s)", "", root.recap.songCount || 0) + "  \u2022  "
                                      + qsTr("%n artist(s)", "", root.recap.artistCount || 0)
                                color: root.appWindow.silverDim
                                font.family: root.appWindow.bodyFont
                                font.pixelSize: 13
                            }
                        }

                        // Days picked can cross years, so they have no year's chart of their own.
                        Item {
                            id: monthChart
                            visible: !root.recap.to
                            readonly property var months: root.toArray(root.recap.months)
                            readonly property real peak: Math.max(1, ...months)
                            Layout.fillWidth: true
                            Layout.preferredHeight: 150
                            Layout.alignment: Qt.AlignBottom

                            Row {
                                anchors.fill: parent
                                spacing: 6

                                Repeater {
                                    model: 12

                                    Item {
                                        id: monthBar
                                        required property int index
                                        readonly property real value: monthChart.months[index] || 0
                                        readonly property bool selected: root.recapMonth === index
                                        width: (monthChart.width - 11 * 6) / 12
                                        height: monthChart.height

                                        Accessible.role: Accessible.Button
                                        Accessible.name: root.monthName(index)
                                        Accessible.onPressAction: barMouse.clicked(null)

                                        Rectangle {
                                            anchors.bottom: monthLabel.top
                                            anchors.bottomMargin: 8
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: Math.min(parent.width, 28)
                                            height: Math.max(3, (parent.height - 28) * monthBar.value / monthChart.peak
                                                                * root.rise(monthBar.index, 12))
                                            radius: 4
                                            color: monthBar.selected ? root.appWindow.recordRed
                                                 : (barMouse.containsMouse && monthBar.value > 0 ? root.appWindow.recordRedHover
                                                 : (monthBar.value > 0 ? root.appWindow.borderVariant : root.appWindow.borderSubtle))

                                            Behavior on height {
                                                enabled: root.growth >= 1
                                                NumberAnimation { duration: UiConstants.durationStd; easing.type: UiConstants.easingStd }
                                            }
                                        }

                                        Label {
                                            id: monthLabel
                                            anchors.bottom: parent.bottom
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            text: Qt.locale().standaloneMonthName(monthBar.index, Locale.ShortFormat)
                                            color: monthBar.selected ? root.appWindow.textPrimary : root.appWindow.silverDim
                                            font.family: root.appWindow.bodyFont
                                            font.pixelSize: 12
                                            font.weight: monthBar.selected ? Font.Bold : Font.Normal
                                        }

                                        MouseArea {
                                            id: barMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            enabled: monthBar.value > 0
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.recapMonth = monthBar.selected ? -1 : monthBar.index
                                        }
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        visible: root.recapHasPlays
                        Layout.fillWidth: true
                        spacing: 24

                        RowLayout {
                            visible: root.recapAlbums.length > 0
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            spacing: 14

                            Cover {
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 64
                                radius: 8
                                track: root.recapAlbums.length ? root.recapAlbums[0].track : ({})
                            }

                            StatCard {
                                label: qsTr("Top album")
                                value: root.recapAlbums.length ? root.recapAlbums[0].name : ""
                                subtitle: root.recapAlbums.length ? root.formatCount(root.recapAlbums[0].plays) : ""
                            }
                        }

                        StatCard {
                            visible: root.recapGenres.length > 0
                            label: qsTr("Top genre")
                            value: root.recapGenres.length ? root.recapGenres[0].name : ""
                            subtitle: root.recapGenres.length ? root.formatCount(root.recapGenres[0].plays) : ""
                        }

                        StatCard {
                            visible: root.shownIsYear && (root.recap.busiestMonth ?? -1) >= 0
                            label: qsTr("Busiest month")
                            value: (root.recap.busiestMonth ?? -1) >= 0 ? root.monthName(root.recap.busiestMonth) : ""
                            subtitle: (root.recap.busiestMonth ?? -1) >= 0
                                ? qsTr("%1 listened").arg(root.formatDurationTotal(root.recap.months[root.recap.busiestMonth] / 1000))
                                : ""
                        }

                        StatCard {
                            visible: root.shownIsYear
                            label: qsTr("Longest Streak")
                            value: qsTr("%n day(s)", "", root.recap.longestStreak || 0)
                            subtitle: qsTr("%n day(s) with music", "", root.recap.daysListened || 0)
                        }
                    }

                    ColumnLayout {
                        id: comparison
                        readonly property var lastYear: root.recap.lastYear || null
                        readonly property int lastYearNumber: root.recap.year - 1
                        Layout.fillWidth: true
                        visible: root.recapHasPlays && root.shownIsYear && lastYear !== null
                        spacing: 14

                        RecapHeading {
                            title: qsTr("Compared with %1").arg(comparison.lastYearNumber)
                            subtitle: qsTr("This year beside the one before")
                        }

                        Repeater {
                            model: comparison.lastYear ? [
                                { label: qsTr("Listening time"),
                                  now: Math.floor((root.recap.listenedMs || 0) / 60000),
                                  before: Math.floor(comparison.lastYear.listenedMs / 60000),
                                  nowText: root.formatDurationTotal((root.recap.listenedMs || 0) / 1000),
                                  beforeText: root.formatDurationTotal(comparison.lastYear.listenedMs / 1000) },
                                { label: qsTr("Plays"),
                                  now: root.recap.plays || 0,
                                  before: comparison.lastYear.plays,
                                  nowText: Number(root.recap.plays || 0).toLocaleString(Qt.locale(), "f", 0),
                                  beforeText: Number(comparison.lastYear.plays).toLocaleString(Qt.locale(), "f", 0) },
                                { label: qsTr("Longest streak"),
                                  now: root.recap.longestStreak || 0,
                                  before: comparison.lastYear.longestStreak,
                                  nowText: qsTr("%n day(s)", "", root.recap.longestStreak || 0),
                                  beforeText: qsTr("%n day(s)", "", comparison.lastYear.longestStreak) }
                            ] : []

                            ColumnLayout {
                                id: meters
                                required property var modelData
                                readonly property real most: Math.max(modelData.now, modelData.before, 1)
                                readonly property int change: modelData.before > 0
                                    ? Math.trunc((modelData.now - modelData.before) * 100 / modelData.before) : 0
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true

                                    Label {
                                        Layout.fillWidth: true
                                        text: meters.modelData.label
                                        color: root.appWindow.textPrimary
                                        font.family: root.appWindow.bodyFont
                                        font.pixelSize: 14
                                    }

                                    Label {
                                        visible: meters.modelData.before > 0
                                        text: meters.change >= 0 ? "+" + meters.change + "%" : "−" + (-meters.change) + "%"
                                        color: meters.change >= 0 ? root.appWindow.accentText : root.appWindow.textSecondary
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                    }
                                }

                                Repeater {
                                    model: [
                                        { year: root.recap.year, value: meters.modelData.now, text: meters.modelData.nowText, current: true },
                                        { year: comparison.lastYearNumber, value: meters.modelData.before, text: meters.modelData.beforeText, current: false }
                                    ]

                                    RowLayout {
                                        id: meterLine
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 12

                                        Label {
                                            Layout.preferredWidth: 40
                                            text: meterLine.modelData.year
                                            color: meterLine.modelData.current ? root.appWindow.accentText : root.appWindow.textSecondary
                                            font.family: root.appWindow.monoFont
                                            font.pixelSize: 11
                                        }

                                        LevelMeter {
                                            progress: meterLine.modelData.value / meters.most
                                            litColor: meterLine.modelData.current ? root.appWindow.recordRed
                                                    : Qt.alpha(root.appWindow.silverDim, 0.6)
                                        }

                                        Item { Layout.fillWidth: true }

                                        Label {
                                            Layout.preferredWidth: 110
                                            horizontalAlignment: Text.AlignRight
                                            text: meterLine.modelData.text
                                            color: meterLine.modelData.current ? root.appWindow.textPrimary : root.appWindow.textSecondary
                                            font.family: root.appWindow.monoFont
                                            font.pixelSize: 13
                                        }
                                    }
                                }
                            }
                        }

                        Label {
                            Layout.topMargin: 4
                            text: qsTr("Top artist")
                            color: root.appWindow.textPrimary
                            font.family: root.appWindow.bodyFont
                            font.pixelSize: 14
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Repeater {
                                model: comparison.lastYear ? [
                                    { year: root.recap.year, artist: root.recapArtists.length ? root.recapArtists[0].name : "", current: true },
                                    { year: comparison.lastYearNumber, artist: comparison.lastYear.topArtists.length ? comparison.lastYear.topArtists[0].name : "", current: false }
                                ] : []

                                Rectangle {
                                    id: topArtistTile
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    implicitHeight: 60
                                    radius: 12
                                    color: root.appWindow.surfaceCard
                                    border.width: 1
                                    border.color: root.appWindow.borderSubtle

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 10

                                        ArtistPhoto {
                                            Layout.preferredWidth: 40
                                            Layout.preferredHeight: 40
                                            artist: topArtistTile.modelData.artist
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 0

                                            Label {
                                                text: topArtistTile.modelData.year
                                                color: topArtistTile.modelData.current ? root.appWindow.accentText : root.appWindow.textSecondary
                                                font.family: root.appWindow.monoFont
                                                font.pixelSize: 11
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: topArtistTile.modelData.artist || "–"
                                                color: root.appWindow.textPrimary
                                                font.family: root.appWindow.bodyFont
                                                font.pixelSize: 14
                                                elide: Text.ElideRight
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        SettingButton {
                            text: qsTr("Open %1 in Rewind").arg(comparison.lastYearNumber)
                            iconName: "rewind"
                            onClicked: {
                                root.showYear(comparison.lastYearNumber)
                                recapScroll.contentY = 0
                            }
                        }
                    }

                    ColumnLayout {
                        id: newArtists
                        readonly property var artists: root.toArray(root.recap.newArtists)
                        Layout.fillWidth: true
                        visible: root.recapHasPlays && root.shownIsYear && artists.length > 0
                        spacing: 4

                        RecapHeading {
                            Layout.bottomMargin: 8
                            title: qsTr("New This Year")
                            subtitle: qsTr("%n artist(s) you first played in %1", "", newArtists.artists.length).arg(root.recap.year)
                        }

                        Repeater {
                            model: newArtists.artists.slice(0, 5)

                            CardBase {
                                id: newArtistRow
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                implicitHeight: 54
                                accessibleName: modelData.name
                                onClicked: root.appWindow.openCatalogDetail("artist", modelData.name, modelData.track)

                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 10

                                    Label {
                                        Layout.preferredWidth: 24
                                        horizontalAlignment: Text.AlignRight
                                        text: newArtistRow.index < 9 ? "0" + (newArtistRow.index + 1) : "" + (newArtistRow.index + 1)
                                        color: root.appWindow.silverDim
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 12
                                    }

                                    ArtistPhoto {
                                        Layout.preferredWidth: 40
                                        Layout.preferredHeight: 40
                                        artist: newArtistRow.modelData.name
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 0

                                        Label {
                                            Layout.fillWidth: true
                                            text: newArtistRow.modelData.name
                                            color: newArtistRow.highlighted ? root.appWindow.recordRedHover : root.appWindow.textPrimary
                                            font.family: root.appWindow.bodyFont
                                            font.pixelSize: 14
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                        }

                                        Label {
                                            text: qsTr("First played %1").arg(new Date(newArtistRow.modelData.firstListen).toLocaleDateString(Qt.locale(), "d MMM"))
                                            color: root.appWindow.textSecondary
                                            font.family: root.appWindow.bodyFont
                                            font.pixelSize: 12
                                        }
                                    }

                                    Label {
                                        Layout.preferredWidth: 60
                                        horizontalAlignment: Text.AlignRight
                                        text: root.formatCount(newArtistRow.modelData.plays)
                                        color: root.appWindow.silverDim
                                        font.family: root.appWindow.monoFont
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        visible: root.recapArtists.length > 0
                        Layout.fillWidth: true
                        spacing: 12

                        SectionHeading {
                            title: qsTr("Top Artists")
                            subtitle: qsTr("Who you played most in %1").arg(root.shownPeriod)
                            shareable: true
                            onShareClicked: root.shareList("artists")
                        }

                        AppListView {
                            Layout.fillWidth: true
                            height: 200
                            orientation: ListView.Horizontal
                            spacing: 16
                            clip: false
                            model: root.recapArtists
                            delegate: ArtistCard {
                                name: modelData.name
                                count: modelData.plays
                                subtitle: root.formatCount(modelData.plays)
                                track: modelData.track
                                cardWidth: 148
                                cardHeight: 200
                                onClicked: root.appWindow.openCatalogDetail("artist", modelData.name, modelData.track)
                            }
                        }
                    }

                    ColumnLayout {
                        visible: root.recapSongs.length > 0
                        Layout.fillWidth: true
                        spacing: 4

                        SectionHeading {
                            Layout.bottomMargin: 8
                            title: qsTr("Top Songs")
                            subtitle: qsTr("Your most played songs of %1").arg(root.shownPeriod)
                            shareable: true
                            onShareClicked: root.shareList("songs")
                        }

                        Repeater {
                            model: root.recapSongs

                            RankedSongRow {
                                required property var modelData
                                required property int index
                                rowItem: modelData
                                rankNumber: index + 1
                                countText: root.formatCount(modelData.plays)
                            }
                        }
                    }

                    MilestonesSection {
                        milestones: root.toArray(root.recap.milestones)
                        // A month shows the milestones reached in it; a year has its own ladder, counted from zero.
                        totals: root.shownIsYear
                            ? ({ minutes: Math.floor((root.recap.listenedMs || 0) / 60000), plays: root.recap.plays || 0 })
                            : null
                        period: root.shownPeriod
                        cardLabel: root.cardLabel(true)
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: root.recapHasPlays && root.toArray(root.recap.hourlyMs).some(ms => ms > 0)
                        spacing: 12

                        RecapHeading {
                            title: qsTr("When You Listen")
                            subtitle: qsTr("Your listening by hour in %1").arg(root.shownPeriod)
                        }

                        HourChart {
                            hours: root.toArray(root.recap.hourlyMs)
                        }
                    }
                }
            }
        }
    }

    MilestonesPage {
        anchors.fill: parent
        visible: root.milestonesView !== null
        period: root.milestonesView ? root.milestonesView.period : ""
        milestones: root.milestonesView ? root.milestonesView.milestones : []
        totals: root.milestonesView ? root.milestonesView.totals : null
        onBackRequested: root.milestonesView = null
        onShareRequested: milestone => root.shareMilestone(root.milestonesView.cardLabel, milestone)
    }

    // Every listen, newest first under its day, read a page at a time as the list nears its end.
    Rectangle {
        id: historyPage
        property int count: 0
        readonly property var listens: visible && count > 0 ? root.toArray(library.recentListens(count)) : []
        anchors.fill: parent
        visible: root.historyOpen
        color: surfaceDeep
        focus: visible
        onVisibleChanged: {
            if (!visible) historyRows.clear()
            count = visible ? 200 : 0
        }
        Keys.onEscapePressed: root.historyOpen = false
        // Rows are only added, so the list keeps its place as each page arrives.
        onListensChanged: {
            if (listens.length < historyRows.count) historyRows.clear()
            for (let row = historyRows.count; row < listens.length; ++row)
                historyRows.append({ day: dayText(listens[row].at), row: row })
        }

        ListModel {
            id: historyRows
        }

        // Keeps clicks and the wheel in its empty spaces from reaching the page underneath.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }

        function dayText(at) {
            const date = new Date(at)
            const today = new Date()
            const yesterday = new Date(today.getFullYear(), today.getMonth(), today.getDate() - 1)
            if (date.toDateString() === today.toDateString()) return qsTr("Today")
            if (date.toDateString() === yesterday.toDateString()) return qsTr("Yesterday")
            return date.toLocaleDateString(Qt.locale(), date.getFullYear() === today.getFullYear() ? "ddd d MMM" : "ddd d MMM yyyy")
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
                    onClicked: root.historyOpen = false
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("History")
                    color: textPrimary
                    font.family: displayFont
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }
            }

            AppListView {
                id: historyList
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                clip: true
                spacing: 4
                bottomMargin: 32
                model: historyRows
                section.property: "day"
                section.delegate: OverlineLabel {
                    required property string section
                    topPadding: 16
                    bottomPadding: 6
                    text: section
                }
                ScrollBar.vertical: AutoHideScrollBar {}
                onAtYEndChanged: if (atYEnd && historyPage.listens.length === historyPage.count) historyPage.count += 200

                delegate: ListenRow {
                    required property int row
                    width: historyList.width
                    listen: historyPage.listens[row]
                    whenText: new Date(listen.at).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
                }
            }
        }
    }

    RecordDatePicker {
        id: datePicker
        first: new Date(root.listenTotals.firstListen || Date.now())
        onPicked: days => {
            root.recapMonth = -1
            root.recapDays = days
        }
    }

    ListeningRecordPoster {
        id: posterDialog
        appWindow: root.appWindow
    }

    ListeningHistoryImport {
        id: importDialog
    }
}
