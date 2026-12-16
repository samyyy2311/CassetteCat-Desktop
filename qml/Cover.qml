import QtQuick
import QtQuick.Effects
import QtQuick.Window

Item {
    id: root
    property var track: ({})
    property real radius: (typeof window !== "undefined" && window.albumArtRadius !== undefined) ? window.albumArtRadius : 8
    property bool keepPreviousArtwork: false
    property bool cacheArtwork: true
    property real stableSourceSize: 0
    property bool showTonearm: false
    property int fillMode: Image.PreserveAspectCrop
    // Sizes go up in steps, so resizing the window doesn't reload every cover at each pixel.
    function sizeStep(size) {
        return Math.ceil(size / 64) * 64
    }
    readonly property int requestedLongEdge: {
        const rawDim = stableSourceSize > 0 ? stableSourceSize : Math.max(width, height)
        const target = (rawDim > 10 ? rawDim : 256) * (Screen.devicePixelRatio || 1)
        return Math.max(64, Math.min(1536, sizeStep(target)))
    }
    // The short edge goes up in much smaller steps: a rounded cover in another shape than its card has its corners cut off.
    function edgeFor(side) {
        return Math.max(4, Math.round(requestedLongEdge * side / Math.max(width, height) / 4) * 4)
    }
    readonly property size requestedSourceSize: providerRounded && width > 0 && height > 0
        ? Qt.size(edgeFor(width), edgeFor(height))
        : Qt.size(requestedLongEdge, requestedLongEdge)

    function normalizeUrl(val) {
        if (!val) return ""
        const str = String(val).trim()
        if (!str || str === "null" || str === "undefined") return ""
        if (str.startsWith("http") && typeof window !== "undefined" && window.offlineBlackout) return ""
        if (str.startsWith("file://") || str.startsWith("http://") || str.startsWith("https://") || str.startsWith("qrc:/") || str.startsWith("image://") || str.startsWith("data:")) {
            return str
        }
        return "file:///" + str.replace(/\\/g, "/")
    }

    // Local artwork is cropped and rounded by the cover image provider; only web images need the mask layers below.
    readonly property bool providerRounded: {
        const src = rawArtworkSource.toString()
        return fillMode === Image.PreserveAspectCrop && (src.startsWith("file:") || src.startsWith("image://cover/"))
    }

    readonly property url artworkSource: {
        const src = rawArtworkSource.toString()
        if (!providerRounded) return src
        if (Math.min(width, height) < 1) return ""
        // Rounded to 16 px for the same reason; the corner is off by under a pixel.
        const shortSide = Math.max(16, Math.round(Math.min(width, height) / 16) * 16)
        const fraction = Math.min(0.5, radius / shortSide).toFixed(3)
        return src.startsWith("image://cover/")
            ? "image://cover/" + fraction + src.slice(src.indexOf("/", 14))
            : "image://cover/" + fraction + "/" + src
    }

    readonly property url rawArtworkSource: {
        // Depend on the remote revision so lazily downloaded server artwork appears.
        streaming.remoteArtRevision
        const currentTrack = root.track || ({})
        if (currentTrack.artworkUrl) return normalizeUrl(currentTrack.artworkUrl)
        const path = currentTrack.filePath || ""
        if (!path) return ""
        if (path.startsWith("subsonic:") || path.startsWith("jellyfin:")) {
            return normalizeUrl(streaming.remoteArtwork(path))
        }
        return normalizeUrl(library.artworkFor(path))
    }

    property bool useB: false
    readonly property var activeImage: useB ? imageB : imageA

    readonly property bool hasArtwork: artworkSource.toString() !== ""
    // The cover image provider answers "no artwork" with a 1x1 image instead of an error.
    function hasNoArt(image) {
        return image.status === Image.Error || (image.status === Image.Ready && image.implicitWidth <= 1)
    }
    readonly property bool currentHasError: hasNoArt(useB ? imageB : imageA)
    readonly property bool anyArtVisible: (imageA.status === Image.Ready && !hasNoArt(imageA) && imageA.opacity > 0.01)
                                       || (imageB.status === Image.Ready && !hasNoArt(imageB) && imageB.opacity > 0.01)
    readonly property bool showingFallback: (!hasArtwork || currentHasError) && !anyArtVisible
    readonly property bool currentTrackPlaying: player.isPlaying && root.track && player.currentTrack
                                              && root.track.filePath === player.currentTrack.filePath

    onArtworkSourceChanged: {
        applyArtworkSource()
    }

    Component.onCompleted: {
        applyArtworkSource()
        countLoading()
    }

    readonly property bool loadingArtwork: hasArtwork && activeImage.status === Image.Loading
    property bool countedLoading: false
    onLoadingArtworkChanged: countLoading()
    Component.onDestruction: if (countedLoading) window.coversLoading--

    function countLoading() {
        if (typeof window === "undefined" || loadingArtwork === countedLoading)
            return
        countedLoading = loadingArtwork
        window.coversLoading += countedLoading ? 1 : -1
    }

    property string appliedRawSource: ""
    function applyArtworkSource() {
        const next = artworkSource.toString()
        const curr = activeImage.source.toString()

        if (next === curr && activeImage.status === Image.Ready) return
        const sameCover = rawArtworkSource.toString() === appliedRawSource
        appliedRawSource = rawArtworkSource.toString()

        // Sources are cleared too: a hidden image left on its old source would be taken as already shown when that
        // source comes back.
        if (!next) {
            imageA.opacity = 0
            imageB.opacity = 0
            imageA.source = ""
            imageB.source = ""
            return
        }

        if (root.keepPreviousArtwork && activeImage.status === Image.Ready && curr !== "") {
            if (useB) {
                imageA.opacity = 0
                imageA.source = next
                useB = false
                if (imageA.status === Image.Ready) {
                    imageA.opacity = 1
                    imageB.opacity = 0
                }
            } else {
                imageB.opacity = 0
                imageB.source = next
                useB = true
                if (imageB.status === Image.Ready) {
                    imageB.opacity = 1
                    imageA.opacity = 0
                }
            }
        } else {
            // The same cover at a new size stays up while it reloads, rather than fading out.
            if (!sameCover || activeImage.status !== Image.Ready)
                activeImage.opacity = 0
            activeImage.source = next
            if (activeImage.status === Image.Ready) {
                activeImage.opacity = 1
            }
        }
    }

    Rectangle {
        id: bgPlaceholder
        anchors.fill: parent
        radius: root.radius
        color: surfaceCard

        // Built only for covers without art; held on every cover, it kept three images per card. Until a cover has a
        // size its artwork can't be asked for, so waiting for one keeps it from being built for every new card.
        Loader {
            anchors.fill: parent
            active: root.showingFallback && root.width > 0 && root.height > 0
            sourceComponent: VinylFallback {
                showTonearm: root.showTonearm
                playing: root.currentTrackPlaying && root.showingFallback
                progress: root.currentTrackPlaying && player.duration > 0 ? player.position / player.duration : 0
            }
        }
    }

    Rectangle {
        id: maskItem
        anchors.fill: parent
        radius: root.radius
        color: "#FFFFFF"
        visible: false
        layer.enabled: root.radius > 0 && !root.providerRounded
        layer.smooth: true
    }

    Item {
        id: imageContainer
        anchors.fill: parent
        layer.enabled: root.radius > 0 && root.anyArtVisible && !root.providerRounded
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: maskItem
        }

        Image {
            id: imageA
            anchors.fill: parent
            sourceSize: root.requestedSourceSize
            fillMode: root.fillMode
            asynchronous: true
            // A resize asks for the cover at a new size; the old one stays up until that's ready.
            retainWhileLoading: true
            cache: root.cacheArtwork
            smooth: true
            mipmap: false
            autoTransform: true
            opacity: 0
            visible: opacity > 0.001

            onStatusChanged: {
                if (status === Image.Ready && !root.useB) {
                    imageA.opacity = 1
                    if (imageB.opacity > 0) imageB.opacity = 0
                } else if (status === Image.Error && !root.useB) {
                    imageA.opacity = 0
                    if (imageB.opacity > 0) imageB.opacity = 0
                }
            }
            onOpacityChanged: {
                if (opacity === 0 && root.useB && status !== Image.Loading) {
                    source = ""
                }
            }
            Behavior on opacity {
                NumberAnimation { duration: UiConstants.durationStd; easing.type: UiConstants.easingStd }
            }
        }

        Image {
            id: imageB
            anchors.fill: parent
            sourceSize: root.requestedSourceSize
            fillMode: root.fillMode
            asynchronous: true
            // A resize asks for the cover at a new size; the old one stays up until that's ready.
            retainWhileLoading: true
            cache: root.cacheArtwork
            smooth: true
            mipmap: false
            autoTransform: true
            opacity: 0
            visible: opacity > 0.001

            onStatusChanged: {
                if (status === Image.Ready && root.useB) {
                    imageB.opacity = 1
                    if (imageA.opacity > 0) imageA.opacity = 0
                } else if (status === Image.Error && root.useB) {
                    imageB.opacity = 0
                    if (imageA.opacity > 0) imageA.opacity = 0
                }
            }
            onOpacityChanged: {
                if (opacity === 0 && !root.useB && status !== Image.Loading) {
                    source = ""
                }
            }
            Behavior on opacity {
                NumberAnimation { duration: UiConstants.durationStd; easing.type: UiConstants.easingStd }
            }
        }
    }
}
