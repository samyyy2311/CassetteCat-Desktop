import QtQuick
import QtQuick.Controls

AppListView {
    id: root
    activeFocusOnTab: true
    onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, ListView.Contain)
    property var tracks: []
    // Album order, so numbers stay right while filtered or sorted.
    property var albumTracks: tracks
    property var appWindow
    property string albumArtist: ""
    property bool showFormatBadge: true
    property real topY: 0

    // A list left at the top stays there as the header grows.
    onOriginYChanged: {
        if (contentY <= topY + 1) positionViewAtBeginning()
        topY = originY
    }

    clip: true
    spacing: 4
    model: root.tracks
    reuseItems: true
    ScrollBar.vertical: AutoHideScrollBar {}

    delegate: FocusScope {
        width: root.width
        height: songRow.height

        SongRow {
            id: songRow
            focus: true
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 36
            anchors.rightMargin: 36
            track: modelData
            number: root.albumArtist ? root.albumTracks.findIndex(track => track.filePath === modelData.filePath) + 1 : 0
            omitArtist: root.albumArtist
            showAlbum: !root.albumArtist
            showFormatBadge: root.showFormatBadge && (typeof window === "undefined" || window.showFormatBadges !== false)
            onClicked: root.appWindow.startPlayback(root.tracks, index, player.shuffleEnabled)
            onFavoriteClicked: if (root.appWindow) root.appWindow.toggleFavorite(modelData.filePath)
        }
    }
}
