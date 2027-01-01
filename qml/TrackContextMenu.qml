import QtQuick
import QtQuick.Controls

Menu {
    id: root
    property var appWindow: (typeof window !== "undefined") ? window : null
    property var track: ({})
    readonly property var artists: track && track.artist ? library.artistNames(track.artist) : []
    // A property, as a child would become a submenu; opens once this menu closes.
    readonly property PlaylistPickerMenu playlistMenu: PlaylistPickerMenu {
        parent: root.parent
        appWindow: root.appWindow
    }

    implicitWidth: 190
    padding: 6

    background: MenuSurface { menu: root }

    AppMenuItem {
        text: qsTr("Play Next")
        icon.name: "skip-forward"
        onTriggered: if (root.appWindow) root.appWindow.insertTrackNext(root.track)
    }

    AppMenuItem {
        text: qsTr("Add to Queue")
        icon.name: "list"
        onTriggered: if (root.appWindow) root.appWindow.appendToQueue(root.track)
    }

    AppMenuItem {
        text: qsTr("Play Next on Phone")
        icon.name: "smartphone"
        visible: phoneRemote.phonePlayback.title !== undefined && !!(root.track && root.track.title) && root.track.format !== "STREAM"
        onTriggered: phoneRemote.playNextOnPhone(root.track.title, root.track.artist || "")
    }

    AppMenuItem {
        readonly property bool stops: !!(root.appWindow && root.appWindow.instantMixSeed && root.track
                                         && root.track.filePath === player.currentTrack.filePath)
        text: stops ? qsTr("Stop Instant Mix") : qsTr("Instant Mix")
        icon.name: "audio-lines"
        visible: !!(root.track && root.track.filePath) && root.track.format !== "STREAM"
        onTriggered: {
            if (stops) root.appWindow.instantMixSeed = null
            else root.appWindow.startInstantMix(root.track)
        }
    }

    AppMenuSeparator {}

    AppMenuItem {
        text: qsTr("Add to Playlist…")
        icon.name: "plus"
        visible: !!(root.track && root.track.filePath) && root.track.format !== "STREAM"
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

    AppMenuSeparator { visible: root.artists.length > 0 || albumItem.visible }

    // One per artist, so every collaborator is reachable.
    Instantiator {
        model: root.artists
        delegate: AppMenuItem {
            required property string modelData
            text: root.artists.length > 1 ? qsTr("Go to %1").arg(modelData) : qsTr("Go to Artist")
            icon.name: "mic"
            onTriggered: root.appWindow.openCatalogDetail("artist", modelData, root.track)
        }
        onObjectAdded: (index, object) => root.insertItem(root.indexOfItem(albumItem), object)
        onObjectRemoved: (index, object) => root.takeItem(root.indexOfItem(object))
    }

    function indexOfItem(item) {
        for (let i = 0; i < count; ++i) {
            if (itemAt(i) === item)
                return i
        }
        return -1
    }

    AppMenuItem {
        id: albumItem
        text: qsTr("Go to Album")
        icon.name: "disc"
        visible: !!(root.track && root.track.album)
        onTriggered: if (root.appWindow && root.track) root.appWindow.openCatalogDetail("album", root.track.album, root.track)
    }

    AppMenuSeparator {}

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
        visible: !!(root.track && root.track.filePath && !root.track.remoteId && !String(root.track.filePath).startsWith("http"))
        onTriggered: if (root.track && root.track.filePath) appSettings.showInFolder(root.track.filePath)
    }

    AppMenuItem {
        text: qsTr("Copy Title")
        icon.name: "copy"
        onTriggered: if (root.track) appSettings.copyToClipboard(root.track.title || root.track.fileName || "")
    }
}
