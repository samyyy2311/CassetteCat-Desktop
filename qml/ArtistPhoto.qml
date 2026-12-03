import QtQuick
import QtQuick.Effects
import QtQuick.Window

// An artist's photo, round unless given a radius, found as the artist cards find it, with a microphone until there is
// one.
Item {
    id: root
    property string artist: ""
    property string imageUrl: ""
    property real radius: width / 2
    readonly property bool ready: photo.status === Image.Ready && imageUrl !== ""
    readonly property bool loading: photo.status === Image.Loading
    // Asked for online and not answered yet. Offline, or with no service to ask, no answer comes.
    property bool waiting: false

    function load() {
        imageUrl = ""
        waiting = false
        if (!artist) return
        const cached = services.getArtistImage(artist)
        if (cached) {
            imageUrl = cached
        } else {
            waiting = true
            services.fetchArtistImage(artist)
        }
    }

    Component.onCompleted: load()
    onArtistChanged: load()

    Connections {
        target: services
        function onArtistImageLoaded(artist, imageUrl) {
            // Names in other scripts have nothing left once reduced to Latin letters, so they're compared whole too.
            const key = name => (name || "").toLowerCase().replace(/[^a-z0-9]/g, "")
            const same = (artist || "").trim().toLowerCase() === root.artist.trim().toLowerCase()
            // Asked again, so a photo chosen, or none, comes before what the signal carries.
            if (root.artist && (same || (key(artist).length > 0 && key(artist) === key(root.artist)))) {
                root.imageUrl = services.getArtistImage(root.artist)
                root.waiting = false
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: surfaceElevated
        visible: !root.ready

        LucideIcon {
            anchors.centerIn: parent
            width: Math.round(parent.width * 0.4)
            height: width
            icon: "mic"
            color: silverDim
        }
    }

    Rectangle {
        id: mask
        anchors.fill: parent
        radius: root.radius
        visible: false
        layer.enabled: true
    }

    Image {
        id: photo
        anchors.fill: parent
        source: root.imageUrl
        sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
        sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        visible: root.ready
        layer.enabled: visible
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: mask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
    }
}
