import QtQuick
import QtQuick.Controls

Menu {
    id: root
    property var appWindow
    property var track: ({})
    // Smart playlists fill themselves from their rules, so only standard ones take songs.
    readonly property var standardPlaylists: (appWindow.playlists || []).filter(playlist => !!playlist.trackPaths)

    implicitWidth: 220
    padding: 6
    background: MenuSurface {}

    Repeater {
        model: root.standardPlaylists

        AppMenuItem {
            required property var modelData
            text: modelData.name
            onTriggered: if (!root.appWindow.addTrackToPlaylist(modelData.id, root.track))
                root.appWindow.playlistStatus = qsTr("Already in that playlist")
        }
    }

    AppMenuItem {
        visible: root.standardPlaylists.length === 0
        height: visible ? implicitHeight : 0
        enabled: false
        text: qsTr("No playlists yet")
    }
}
