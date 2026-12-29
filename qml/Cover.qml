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
    property bool liftsTonearm: false
    property int fillMode: Image.PreserveAspectCrop
    // Stepped sizes, so resizing doesn't reload covers every pixel.
    function sizeStep(size) {
        return Math.ceil(size / 64) * 64
    }
    readonly property int requestedLongEdge: {
        const rawDim = stableSourceSize > 0 ? stableSourceSize : Math.max(width, height)
        const target = (rawDim > 10 ? rawDim : 256) * (Screen.devicePixelRatio || 1)
        return Math.max(64, Math.min(1536, sizeStep(target)))
    }
    // Finer steps on the short edge, or a cover in another shape gets its corners cut.
    function edgeFor(side) {
        return Math.max(4, Math.round(requestedLongEdge * side / Math.max(width, height) / 4) * 4)
    }
    // Qt multiplies a provider's size by the screen's scale itself.
    readonly property real providerScale: artworkSource.toString().startsWith("image:") ? Screen.devicePixelRatio || 1 : 1
    readonly property size requestedSourceSize: providerRounded && width > 0 && height > 0
        ? Qt.size(edgeFor(width) / providerScale, edgeFor(height) / providerScale)
        : Qt.size(requestedLongEdge / providerScale, requestedLongEdge / providerScale)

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

    // The provider crops and rounds local art; only web images need the masks.
    readonly property bool providerRounded: {
        const src = rawArtworkSource.toString()
        return fillMode === Image.PreserveAspectCrop && (src.startsWith("file:") || src.startsWith("image://cover/"))
    }

    readonly property url artworkSource: {
        const src = rawArtworkSource.toString()
        if (!providerRounded) return src
        if (Math.min(width, height) < 1) return ""
        // Rounded to 16 px for the same reason; off by under a pixel.
        const shortSide = Math.max(16, Math.round(Math.min(width, height) / 16) * 16)
        const fraction = Math.min(0.5, radius / shortSide).toFixed(3)
        return src.startsWith("image://cover/")
            ? "image://cover/" + fraction + src.slice(src.indexOf("/", 14))
            : "image://cover/" + fraction + "/" + src
    }

    readonly property url rawArtworkSource: {
        // So lazily downloaded server art appears.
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
    // The provider answers no artwork with a 1x1 image.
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

        // A hidden image left on its old source would read as already shown when it returns.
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
            // The same cover at a new size stays up while reloading.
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

        // Only for covers without art, and only once sized, so it isn't built for every new card.
        Loader {
            anchors.fill: parent
            active: root.showingFallback && root.width > 0 && root.height > 0
            sourceComponent: VinylFallback {
                liftsTonearm: root.liftsTonearm
                playing: root.currentTrackPlaying && root.showingFallback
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
