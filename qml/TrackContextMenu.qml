import QtQuick
import QtQuick.Controls

Menu {
    id: root
    property var appWindow: (typeof window !== "undefined") ? window : null
    property var track: ({})
    // A property rather than a child, which a Menu would turn into a submenu; it opens once this menu has closed.
    readonly property PlaylistPickerMenu playlistMenu: PlaylistPickerMenu {
        parent: root.parent
        appWindow: root.appWindow
    }

    implicitWidth: 190
    padding: 6

    background: MenuSurface {}

    AppMenuItem {
        text: qsTr("Play Next")
        icon.name: "list"
        onTriggered: if (root.appWindow) root.appWindow.insertTrackNext(root.track)
    }

    AppMenuItem {
        text: qsTr("Play Next on Phone")
        icon.name: "smartphone"
        visible: phoneRemote.phonePlayback.title !== undefined && !!(root.track && root.track.title) && root.track.format !== "STREAM"
        onTriggered: phoneRemote.playNextOnPhone(root.track.title, root.track.artist || "")
    }

    AppMenuItem {
        text: qsTr("Add to Queue")
        icon.name: "list"
        onTriggered: if (root.appWindow) root.appWindow.appendToQueue(root.track)
    }

    AppMenuItem {
        text: qsTr("Add to Playlist…")
        icon.name: "plus"
        visible: !!(root.track && root.track.filePath) && root.track.format !== "STREAM"
        // Set when opened, so a song that ends meanwhile doesn't change which one is added.
        onTriggered: {
            root.playlistMenu.track = root.track
            root.playlistMenu.popup()
        }
    }

    AppMenuItem {
        text: root.appWindow && root.track && root.appWindow.isFavorite(root.track.filePath)
            ? qsTr("Remove Favorite") : qsTr("Add to Favorites")
        icon.name: "heart"
        onTriggered: if (root.appWindow && root.track) root.appWindow.toggleFavorite(root.track.filePath)
    }

    AppMenuItem {
        readonly property string mainArtist: root.track && root.track.artist ? (library.artistNames(root.track.artist)[0] || root.track.artist) : ""
        text: qsTr("Go to Artist")
        icon.name: "mic"
        visible: mainArtist.length > 0
        onTriggered: root.appWindow.openCatalogDetail("artist", mainArtist, root.track)
    }

    AppMenuItem {
        text: qsTr("Go to Album")
        icon.name: "disc"
        visible: !!(root.track && root.track.album)
        onTriggered: if (root.appWindow && root.track) root.appWindow.openCatalogDetail("album", root.track.album, root.track)
    }

    AppMenuItem {
        text: qsTr("Search Cover Art")
        icon.name: "image"
        visible: !!(root.track && (root.track.album || root.track.title))
        onTriggered: if (root.appWindow && root.track) root.appWindow.openCoverSearch(root.track.album || root.track.title, root.track.artist || "", root.track.filePath || "")
    }

    AppMenuItem {
        text: qsTr("Edit Metadata")
        icon.name: "pencil"
        visible: !!(root.track && root.track.filePath && !root.track.remoteId && !String(root.track.filePath).startsWith("http"))
        onTriggered: if (root.appWindow && root.track) root.appWindow.openTrackMetadataEditor(root.track)
    }

    AppMenuItem {
        text: qsTr("Show in Folder")
        icon.name: "folder"
        visible: !!(root.track && root.track.filePath && !String(root.track.filePath).startsWith("http"))
        onTriggered: if (root.track && root.track.filePath) appSettings.showInFolder(root.track.filePath)
    }

    AppMenuItem {
        text: qsTr("Copy Title")
        icon.name: "copy"
        onTriggered: if (root.track) appSettings.copyToClipboard(root.track.title || root.track.fileName || "")
    }
}
