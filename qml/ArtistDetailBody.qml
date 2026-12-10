import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: root
    property var tracks: []
    property string title: ""
    property var albumGroups: []
    property real contentWidth: 0
    property var appWindow
    readonly property var mostPlayed: tracks.filter(track => (appWindow.playCounts[track.filePath] || 0) > 0)
        .sort((a, b) => appWindow.playCounts[b.filePath] - appWindow.playCounts[a.filePath])
        .slice(0, 5)
    readonly property var recentlyAdded: tracks.filter(track => (appWindow.seenAt[track.filePath] || 0) > 0)
        .sort((a, b) => appWindow.seenAt[b.filePath] - appWindow.seenAt[a.filePath])
        .slice(0, 5)
    // A release counts as a single when its name says so, or it holds one song named like the release.
    // It is an appearance when someone else leads it.
    readonly property var releaseSections: {
        const isSingle = group => /\b(single|ep)\b/i.test(group.name)
            || (group.count === 1 && (group.track.title || "").toLowerCase() === group.name.toLowerCase())
        // The full name is checked first, as a name like AC/DC splits into parts.
        const name = title.trim().toLowerCase()
        const isAppearance = group => (group.track.artist || "").trim().toLowerCase() !== name
            && appWindow.splitArtists(group.track.artist || "")[0].trim().toLowerCase() !== name
        const own = albumGroups.filter(group => !isAppearance(group))
        return [{ title: qsTr("Albums"), releases: own.filter(group => !isSingle(group)) },
                { title: qsTr("Singles & EPs"), releases: own.filter(isSingle) },
                { title: qsTr("Appears On"), releases: albumGroups.filter(isAppearance) }]
            .filter(section => section.releases.length > 0)
    }

    signal albumRequested(string name, var track)

    component SectionTitle: Label {
        color: root.appWindow.textStrong
        font.family: root.appWindow.displayFont
        font.pixelSize: 21
        font.weight: Font.Bold
        font.letterSpacing: -0.35
    }

    component SongSection: ColumnLayout {
        property alias title: sectionTitle.text
        property var songs: []
        Layout.fillWidth: true
        visible: songs.length > 0
        spacing: 8

        SectionTitle { id: sectionTitle }

        Repeater {
            model: parent.songs

            SongRow {
                required property var modelData
                Layout.fillWidth: true
                track: modelData
                activeFocusOnTab: true
                showAlbum: true
                omitArtist: root.title
                showFormatBadge: false
                onClicked: root.appWindow.startPlayback(root.tracks, Math.max(0, root.tracks.findIndex(track => track.filePath === modelData.filePath)), player.shuffleEnabled)
                onFavoriteClicked: root.appWindow.toggleFavorite(modelData.filePath)
            }
        }
    }

    width: root.contentWidth
    spacing: 0

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 36
        anchors.rightMargin: 36
        visible: root.tracks.length > 0
        spacing: 36

        SongSection {
            title: qsTr("Most Played")
            songs: root.mostPlayed
        }

        SongSection {
            title: qsTr("Recently Added")
            songs: root.recentlyAdded
        }

        Repeater {
            model: root.releaseSections

            ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 12

                SectionTitle { text: modelData.title }

                AppListView {
                    id: releaseList
                    readonly property int visibleCards: Math.max(2, Math.floor((width + spacing) / (180 + spacing)))
                    readonly property real cardWidth: Math.floor((width - (visibleCards - 1) * spacing) / visibleCards)
                    activeFocusOnTab: true
                    onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
                    Layout.fillWidth: true
                    Layout.preferredHeight: cardWidth + 72
                    orientation: ListView.Horizontal
                    clip: false
                    spacing: 16
                    snapMode: ListView.SnapToItem
                    model: modelData.releases
                    reuseItems: true

                    delegate: AlbumCard {
                        required property var modelData
                        cardWidth: releaseList.cardWidth
                        cardHeight: releaseList.cardWidth + 72
                        name: modelData.name
                        subtitle: (modelData.year ? modelData.year + " • " : "") + qsTr("%n song(s)", "", modelData.count)
                        count: modelData.count
                        track: modelData.track
                        onClicked: root.albumRequested(modelData.name, modelData.track)
                    }
                }
            }
        }
    }
}
