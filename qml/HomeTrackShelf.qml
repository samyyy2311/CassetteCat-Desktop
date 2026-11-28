import QtQuick

Column {
    id: root
    property string title: ""
    property string subtitle: ""
    property var tracks: []

    signal trackSelected(var track)
    signal shuffleSelected()

    spacing: 16

    HomeSectionHeader {
        title: root.title
        subtitle: root.subtitle
        onPlayClicked: {
            if (root.tracks.length > 0) root.trackSelected(root.tracks[0])
        }
        onShuffleClicked: root.shuffleSelected()
    }

    AppListView {
        activeFocusOnTab: true
        onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
        width: parent.width
        height: 225
        orientation: ListView.Horizontal
        spacing: 16
        clip: false
        reuseItems: true
        model: root.tracks

        delegate: SongCard {
            cardWidth: 150
            cardHeight: 225
            track: modelData
            onClicked: root.trackSelected(track)
        }
    }
}
