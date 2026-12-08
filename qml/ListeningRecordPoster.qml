import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Window
import "RecordCards.js" as RecordCards

// Cards of the record to share, over the whole window, each playing its song. As a show it opens on a title page,
// plays the cards through as a story (a segment each across the top, a click on the right or the right arrow for the
// next and on the left for the one before, moving on by itself and holding while pressed or paused with Space) and
// ends on every card side by side, to copy or save the one picked. Otherwise it opens on that last page straight away.
// The cards are the ones RecordCards.js makes, drawn at a story's 1080 by 1920.
Popup {
    id: root
    required property var appWindow
    property var cards: []
    property var wall: []
    // The same cards ranked by minutes, for a list that can rank either way.
    property var minuteCards: []
    property bool byMinutes: false
    property bool show: false
    property string heading: ""
    property string title: ""
    property string stage: "end"
    property int current: 0
    property int picked: 0
    property real progress: 0
    // The card that last left the story, which keeps its push in as it slides away.
    property int leaving: -1
    property real leavingPush: 0
    property bool paused: false
    property bool holding: false
    readonly property bool held: paused || holding
    // With the system's animations off, the cards are shown settled and fade into one another instead of moving.
    property bool calm: false
    property int picturesLoading: 0
    // The cards are made and their pictures asked for; they show once every picture is in, or after a few seconds
    // without an answer for an artist's photo, and stay shown when ranked the other way.
    // Cards are built a few at a time, so the loading bar keeps moving while a whole year's are made.
    property int cardsBuilt: 0
    readonly property bool settled: cardsBuilt >= shownCards.length
    property bool patienceOver: false
    property bool revealed: false
    property bool exporting: false
    // Moves on with each export and on closing, so a grab finishing late can't touch the export after it.
    property int exportId: 0
    property var pendingExport: null
    // The card going out, as picked when Copy or Save was pressed, and how that went.
    property var exportedCard: ({})
    property string exportStatus: ""
    property bool resumeAfter: false
    property bool muted: appSettings.value("share/muted", false) === true || appSettings.value("share/muted", false) === "true"

    readonly property var tones: [262, 192, 338, 252, 146, 220, 352, 110, 322]
    // Colours read off cards' art, by leadKey, as RecordCards.artTone gives them; null for art that didn't load.
    property var artTones: ({})
    readonly property int cardMs: 7000
    readonly property var shownCards: byMinutes && minuteCards.length > 0 ? minuteCards : cards
    readonly property var playingCard: stage === "story" ? shownCards[current] : stage === "end" ? shownCards[picked] : shownCards[0]
    readonly property var playingSong: revealed && opened && playingCard ? playingCard.song || null : null
    // Where the cards sit: the story's fill its slot, the last page's are smaller, side by side.
    readonly property Item slot: stage === "story" ? storySlot : endSlot
    readonly property real cardScale: Math.max(0.05, Math.min(slot.height / 1920, slot.width / 1080))
    readonly property point cardCentre: slot.mapToItem(deck, slot.width / 2, slot.height / 2)
    readonly property real storyScale: Math.max(0.05, Math.min(storySlot.height / 1920, storySlot.width / 1080))
    property real position: current
    property real pickPosition: picked
    Behavior on position {
        enabled: root.stage === "story"
        NumberAnimation { duration: 450; easing.type: Easing.OutCubic }
    }
    Behavior on pickPosition {
        enabled: root.stage === "end"
        NumberAnimation { duration: 300; easing.type: Easing.OutCubic }
    }

    // A set of cards; options are {show, heading, title, minuteCards, byMinutes, wall}, wall being tracks whose covers
    // the title page shows first.
    function showCards(list, options) {
        calm = !appSettings.systemAnimations()
        cards = list
        wall = options.wall || []
        minuteCards = options.minuteCards || []
        byMinutes = !!options.byMinutes
        show = !!options.show && list.length > 1
        heading = options.heading || ""
        title = options.title || ""
        stage = show ? "intro" : "end"
        current = 0
        picked = 0
        progress = 0
        leaving = -1
        paused = false
        artTones = {}
        revealed = false
        patienceOver = false
        open()
        patience.restart()
    }

    // A card's colours, as the phone's: those of its tone in a set, or else of its art once read, the app's red until
    // then or with none. Art with hardly any colour gives greys.
    function coloursOf(card) {
        const red = root.appWindow.recordRed
        const tone = card && card.tone >= 0 ? { hue: tones[card.tone % tones.length] / 360, saturation: 0.6, mono: false }
                   : artTones[leadKey(leadOf(card))]
                     || { hue: Math.max(0, red.hslHue), saturation: Math.min(0.8, Math.max(0.45, red.hslSaturation)), mono: false }
        const shade = (saturation, lightness) => Qt.hsla(tone.hue, saturation, lightness, 1)
        const mono = tone.mono
        return {
            panel: shade(tone.saturation, mono ? 0.16 : 0.28),
            accent: shade(mono ? 0.04 : 0.9, 0.84),
            text: shade(0.2, 0.97),
            muted: shade(tone.saturation * 0.4, 0.8),
            line: shade(tone.saturation, mono ? 0.24 : 0.36),
            dim: shade(tone.saturation * 0.8, mono ? 0.34 : 0.46)
        }
    }

    function panelOf(card) {
        return coloursOf(card).panel
    }

    function leadKey(lead) {
        return !lead ? "" : lead.artist ? "artist:" + lead.artist.toLowerCase() : RecordCards.songKey(lead.track || {})
    }

    // The art a card's ground is washed with: its own, its song on repeat, or the song it plays.
    function leadOf(card) {
        const body = (card && card.body) || {}
        return card && card.art && card.art.length > 0 ? card.art[0]
             : body.repeat ? body.repeat.art : card && card.song ? { track: card.song } : null
    }

    function countLoading(counter, delta) {
        counter.loading += delta
        if (counter.counted) picturesLoading += delta
    }

    function start() {
        if (!revealed) return
        current = 0
        progress = 0
        leaving = -1
        stage = "story"
        paused = false
        runProgress()
    }

    function finish() {
        progressAnimation.stop()
        picked = shownCards.length - 1
        stage = "end"
    }

    function step(delta) {
        if (stage === "intro") {
            if (delta > 0) start()
        } else if (stage === "story") {
            const next = current + delta
            if (next < 0) return
            if (next >= shownCards.length) {
                finish()
                return
            }
            leaving = current
            leavingPush = progress
            progress = 0
            current = next
            runProgress()
        } else {
            picked = Math.max(0, Math.min(shownCards.length - 1, picked + delta))
        }
    }

    // Each card fills its segment over a few seconds and then moves on, holding while held.
    function runProgress() {
        progressAnimation.stop()
        if (stage !== "story" || !revealed || held) return
        progressAnimation.duration = (1 - progress) * cardMs
        progressAnimation.start()
    }

    // The picked card at full size, framed as it goes out: a little smaller, rounded and lifted by a soft shadow, over
    // its own ground. Waits for its pictures, so the image is never missing one.
    function exportCard(card, use) {
        exportId++
        exportedCard = card
        exportStatus = ""
        pendingExport = use
        exporting = true
        exportPatience.restart()
        Qt.callLater(grabFrame)
    }

    // An artist's photo that never answers, as offline, goes out with the cover in its place after a few seconds.
    function grabFrame() {
        if (!pendingExport || (exportedFace.loading > 0 && exportPatience.running)) return
        exportPatience.stop()
        // Taken now, so a later grab can't start for this export or hand its image to the next one.
        const use = pendingExport
        const id = exportId
        pendingExport = null
        const started = frame.grabToImage(result => {
            if (id !== root.exportId) return
            root.exporting = false
            use(result)
        })
        if (!started) {
            exporting = false
            exportStatus = qsTr("Couldn't make the image. Try again.")
        }
    }

    function saveCard(card, url) {
        exportCard(card, result => {
            root.exportStatus = appSettings.saveImage(url, result.image)
                ? qsTr("Image saved") : qsTr("Couldn't save the card. Check there's space and try again.")
        })
    }

    function copyCard(card) {
        exportCard(card, result => {
            root.exportStatus = appSettings.copyImageToClipboard(result.image)
                ? qsTr("Image copied") : qsTr("Couldn't copy the card. Try again.")
        })
    }

    // Closing, or the page going away with the poster open, stops the cards' song and gives back what was playing.
    function release() {
        progressAnimation.stop()
        exportPatience.stop()
        exportId++
        pendingExport = null
        exporting = false
        exportStatus = ""
        fadeOut.stop()
        fadeIn.stop()
        fade = 0
        previewPlayer.load("")
        if (resumeAfter) player.play()
        resumeAfter = false
    }

    onSettledChanged: if (settled && (picturesLoading <= 0 || patienceOver)) revealed = true
    onPicturesLoadingChanged: if (settled && (picturesLoading <= 0 || patienceOver)) revealed = true
    onPatienceOverChanged: if (patienceOver && settled) revealed = true
    // Fades in, but hides again at once, or the last set would show as the next opens.
    onRevealedChanged: {
        if (revealed) {
            revealAnimation.start()
        } else {
            revealAnimation.stop()
            opacity = 0.01
        }
        runProgress()
    }
    onHeldChanged: {
        runProgress()
        if (held) previewPlayer.pause()
        else if (previewPlayer.path !== "") previewPlayer.play()
    }
    onPlayingSongChanged: cueSong()
    onMutedChanged: {
        appSettings.setValue("share/muted", muted)
        cueSong()
    }

    // What was playing pauses while the cards play their songs, and carries on from there afterwards.
    onOpened: {
        resumeAfter = player.isPlaying
        if (resumeAfter) player.pause()
        content.forceActiveFocus()
    }
    onClosed: release()
    Component.onDestruction: release()

    parent: Overlay.overlay
    // While the cards are made and their pictures load, the page stays in view with its loading bar. Not quite
    // transparent, as the scene graph skips drawing anything fully so, and each card has to be drawn once ahead.
    opacity: 0.01
    Overlay.modal: Item {}
    x: 0
    y: 0
    width: parent ? parent.width : 1200
    height: parent ? parent.height : 800
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        // A deeper shade of the card's colour, so the card keeps its edge against it.
        color: root.stage === "intro" ? "#000000"
             : Qt.darker(root.panelOf(root.shownCards[root.stage === "story" ? root.current : root.picked]), 2.2)
        Behavior on color { ColorAnimation { duration: 450 } }
    }

    Timer {
        id: patience
        interval: 4000
        onTriggered: root.patienceOver = true
    }

    Timer {
        id: exportPatience
        interval: 4000
        onTriggered: root.grabFrame()
    }

    NumberAnimation {
        id: revealAnimation
        target: root
        property: "opacity"
        to: 1
        duration: 250
    }

    NumberAnimation {
        id: progressAnimation
        target: root
        property: "progress"
        to: 1
        onFinished: root.step(1)
    }

    // Each card's song from about a third of the way in, faded in and out between cards.
    property string cuedSong: ""
    // The fade alone, so a volume change from elsewhere still reaches a song already playing.
    property real fade: 0

    Binding {
        target: previewPlayer
        property: "volume"
        value: root.fade * player.volume
    }

    function cueSong() {
        const song = muted ? null : playingSong
        cuedSong = song ? song.filePath || "" : ""
        if (cuedSong !== previewPlayer.path) {
            fadeOut.restart()
        } else if (fadeOut.running) {
            // Back to the song still playing before it was swapped: it fades back in instead.
            fadeOut.stop()
            fadeIn.restart()
        }
    }

    Connections {
        target: previewPlayer
        function onReady() {
            if (!root.held) previewPlayer.play()
            fadeIn.restart()
        }
    }

    SequentialAnimation {
        id: fadeOut
        NumberAnimation { target: root; property: "fade"; to: 0; duration: 250 }
        ScriptAction { script: previewPlayer.load(root.cuedSong) }
    }

    NumberAnimation {
        id: fadeIn
        target: root
        property: "fade"
        to: 1
        duration: 700
    }

    // A line of a card's words, placed by its baseline, as the phone draws them.
    component CardLine : Text {
        property real baselineAt: 0
        property string style: "body"
        property real size: 30

        y: baselineAt - baselineOffset
        font.family: style === "body" ? "IBM Plex Sans" : style === "pixel" ? "Silkscreen" : "Space Grotesk"
        font.weight: style === "bold" ? Font.Bold : style === "light" ? Font.Light : style === "label" ? Font.Medium : Font.Normal
        font.pixelSize: size
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }

    // A song's artwork or an artist's photo, cropped to fill; the cat's mark on a tile of the card's colour stands in
    // for none. Counts towards what the cards wait for while it loads.
    component CardPicture : Item {
        id: picture
        property var art: null
        property real radius: 0
        property color tile: "#333333"
        property color mark: "#555555"
        // What its loading counts towards: a card, or the title page.
        property var counter: null
        readonly property var photo: photoLoader.item
        readonly property bool photoReady: !!photo && photo.ready
        readonly property bool loading: cover.loadingArtwork || (!!photo && (photo.loading || photo.waiting))
        // Once its art has come, or failed to: the address of the picture it shows, or "" for none.
        readonly property bool artSettled: !loading && (!photoLoader.active || !!photo)
                                           && (photoReady || cover.showingFallback || cover.activeImage.status === Image.Ready)
        readonly property string artUrl: photoReady ? photo.imageUrl : cover.showingFallback ? "" : String(cover.activeImage.source)
        property bool counted: false

        function recount() {
            if (!counter || loading === counted) return
            counted = loading
            root.countLoading(counter, loading ? 1 : -1)
        }

        onLoadingChanged: recount()
        Component.onCompleted: recount()
        Component.onDestruction: if (counted) root.countLoading(counter, -1)

        Rectangle {
            anchors.fill: parent
            radius: picture.radius
            color: picture.tile

            // Made only for a tile left without art, as most have some and a whole year's cards hold many.
            Loader {
                anchors.centerIn: parent
                active: !picture.loading && !picture.photoReady && cover.showingFallback
                sourceComponent: LucideIcon {
                    width: Math.min(picture.width, picture.height) * 0.4
                    height: width
                    icon: "logo"
                    color: picture.mark
                }
            }
        }

        Cover {
            id: cover
            anchors.fill: parent
            radius: picture.radius
            track: picture.art && picture.art.track ? picture.art.track : ({})
            visible: !showingFallback && !picture.photoReady
        }

        Loader {
            id: photoLoader
            anchors.fill: parent
            active: !!(picture.art && picture.art.artist)
            visible: picture.photoReady
            sourceComponent: ArtistPhoto {
                radius: picture.radius
                artist: picture.art.artist
            }
        }
    }

    // The ground a card stands on: its art as a soft wash darkened under its colour, faint grooves like a record's,
    // turning off one corner, and a fine grain. No art leaves the plain colour under the grooves.
    component Ground : Item {
        id: ground
        property color panel: "#000000"
        property var art: null
        property var counter: null
        // Shared grooves to show instead of painting its own.
        property Item grooves: null
        readonly property alias picture: wash

        Rectangle {
            anchors.fill: parent
            color: ground.panel
        }

        // Loads the art for the wash, unseen.
        CardPicture {
            id: wash
            width: 24
            height: 24
            opacity: 0
            art: ground.art
            counter: ground.counter
        }

        // Only the art's colours, as on the phone: cropped to the ground's shape, drawn 24 pixels wide, blurred with its
        // edges held, so nothing fades in at them, then stretched over the whole ground. A canvas holds the screen's
        // pixels, so it's sized for 24 of those.
        Canvas {
            readonly property string url: wash.artSettled ? wash.artUrl : ""
            readonly property int rows: Math.max(4, Math.round(24 * ground.height / Math.max(1, ground.width)))
            visible: !!ground.art && url !== ""
            // Whole points, or at scalings such as 200% the canvas loses its last part row and the ground's edge
            // shows unwashed; the wash is stretched to fill it.
            width: Math.ceil(24 / Screen.devicePixelRatio)
            height: Math.ceil(rows / Screen.devicePixelRatio)
            x: (ground.width - width) / 2
            y: (ground.height - height) / 2
            scale: ground.width / width
            smooth: true

            onUrlChanged: if (url) {
                loadImage(url)
                if (isImageLoaded(url)) requestPaint()
            }
            onImageLoaded: requestPaint()
            onPaint: {
                if (!url || !isImageLoaded(url)) return
                const context = getContext("2d")
                // Art is square, so its middle is what fits the ground's shape.
                context.drawImage(url, (width - height) / 2, 0, height, height)
                const pixels = context.getImageData(0, 0, 24, rows)
                RecordCards.blurPixels(pixels.data, 24, rows)
                // putImageData leaves a Qt canvas as it was; drawing the pixels as an image doesn't.
                context.drawImage(pixels, 0, 0, width, height)
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: !!ground.art
            color: Qt.alpha(ground.panel, 0.7)
        }

        // A card's are the same on every card, so a card's ground shows the ones drawn once for all of them.
        ShaderEffectSource {
            anchors.fill: parent
            visible: !!ground.grooves
            sourceItem: ground.grooves
        }

        Loader {
            anchors.fill: parent
            active: !ground.grooves
            sourceComponent: Grooves {}
        }
    }

    // Painting these at a card's size is slow, so a card's are only ever painted once.
    component Grooves : Canvas {
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.strokeStyle = "rgba(255, 255, 255, 0.05)"
            ctx.lineWidth = 2
            for (let radius = 120; radius < height; radius += 18) {
                ctx.beginPath()
                ctx.arc(width * 0.92, height * 0.84, radius, 0, 2 * Math.PI)
                ctx.stroke()
            }
            ctx.fillStyle = "rgba(255, 255, 255, 0.07)"
            let state = 1
            const next = () => {
                state = (Math.imul(state, 1664525) + 1013904223) >>> 0
                return state / 4294967296
            }
            for (let i = 0; i < 8000; ++i) ctx.fillRect(next() * width, next() * height, 2, 2)
        }
    }

    // Reads a card's colour off its art, drawn small: RecordCards.artTone of its pixels.
    Canvas {
        id: toneReader
        // 24 of the screen's pixels, which a canvas holds.
        width: 24 / Screen.devicePixelRatio
        height: 24 / Screen.devicePixelRatio
        visible: false
        // The picture's address by key, while it loads.
        property var reading: ({})

        function read(key, url) {
            if (key in reading) return
            if (!url) {
                // After the change that asked has finished, as the answer changes whether it's waiting.
                Qt.callLater(() => root.artTones = Object.assign({}, root.artTones, { [key]: null }))
                return
            }
            reading[key] = url
            loadImage(url)
            requestPaint()
        }

        onImageLoaded: requestPaint()
        onPaint: {
            const context = getContext("2d")
            for (const key in reading) {
                const url = reading[key]
                if (!isImageLoaded(url)) continue
                context.clearRect(0, 0, width, height)
                context.drawImage(url, 0, 0, width, height)
                const tone = RecordCards.artTone(context.getImageData(0, 0, 24, 24).data)
                unloadImage(url)
                delete reading[key]
                root.artTones = Object.assign({}, root.artTones, { [key]: tone })
            }
        }
    }

    Grooves {
        id: cardGrooves
        width: 1080
        height: 1920
        visible: false
        layer.enabled: true
    }

    // The number, very large, with what it counts under it; or a headline in its place, such as a month's name.
    component Counter : Item {
        id: counterBlock
        property var look: null
        property var value: ({})
        property bool numberHidden: false
        readonly property string number: value.headline || RecordCards.count(value.value || 0)
        // A word as the headline can be wider than a number, so it shrinks to fit.
        readonly property real size: look.fit("light", number, 210, 96, 6, width)
        readonly property real numberBaseline: size * 0.82
        // Clear of any letter reaching below the line, as in "September".
        readonly property rect bounds: look.lightMetrics.tightBoundingRect(number)
        readonly property real unitBaseline: numberBaseline + 64 + (bounds.y + bounds.height) * size / 100
        readonly property real captionBaseline: unitBaseline + 52

        implicitHeight: (value.caption ? captionBaseline : unitBaseline) + 72

        CardLine {
            opacity: counterBlock.numberHidden ? 0 : 1
            baselineAt: counterBlock.numberBaseline
            width: counterBlock.width
            style: "light"
            size: counterBlock.size
            color: counterBlock.look.text
            text: counterBlock.number
        }

        CardLine {
            baselineAt: counterBlock.unitBaseline
            width: counterBlock.width
            style: "bold"
            size: 44
            color: counterBlock.look.accent
            text: counterBlock.value.unit || ""
        }

        CardLine {
            visible: !!counterBlock.value.caption
            baselineAt: counterBlock.captionBaseline
            width: counterBlock.width
            size: 34
            color: counterBlock.look.muted
            text: counterBlock.value.caption || ""
        }
    }

    // Ranked names, large, in a column under their title. A list on its own grows with the room, its names with it.
    component NameList : Item {
        id: nameList
        property var look: null
        property var section: ({})
        property real room: 0
        property bool values: false
        // Only as many rows as fit, so a long list never runs into the foot.
        readonly property var rows: (section.rows || []).slice(0, Math.min(section.shown || 0, Math.max(1, Math.floor((room - 56) / 64))))
        readonly property real rowHeight: Math.max(64, Math.min(values ? 132 : 88, (room - 56) / Math.max(1, rows.length)))
        readonly property real grow: Math.max(1, rowHeight / 88)

        implicitHeight: 56 + rows.length * rowHeight

        CardLine {
            baselineAt: 30
            width: nameList.width
            style: "label"
            color: nameList.look.muted
            text: nameList.section.title || ""
        }

        Repeater {
            model: nameList.rows

            Item {
                id: nameRow
                required property var modelData
                required property int index
                readonly property real baselineY: 56 + index * nameList.rowHeight + nameList.rowHeight * 0.68
                readonly property real valueWidth: nameList.values && modelData.value
                    ? nameList.look.widthOf("label", modelData.value, 30) + 20 : 0
                width: nameList.width

                // Ranks are right-aligned in their own column, so a two-digit rank never runs into its name.
                CardLine {
                    baselineAt: nameRow.baselineY
                    width: 46 * nameList.grow
                    horizontalAlignment: Text.AlignRight
                    style: "bold"
                    size: 40 * nameList.grow
                    color: nameList.look.accent
                    text: nameRow.index + 1
                }

                CardLine {
                    x: 70 * nameList.grow
                    baselineAt: nameRow.baselineY
                    width: nameList.width - x - nameRow.valueWidth
                    style: "bold"
                    size: 46 * nameList.grow
                    color: nameList.look.text
                    text: nameRow.modelData.title
                }

                CardLine {
                    visible: nameList.values && !!nameRow.modelData.value
                    baselineAt: nameRow.baselineY
                    width: nameList.width
                    horizontalAlignment: Text.AlignRight
                    style: "label"
                    color: nameList.look.muted
                    text: nameRow.modelData.value || ""
                }
            }
        }
    }

    // Ranked rows with each one's picture and its count.
    component PictureList : Item {
        id: pictureList
        property var look: null
        property var section: ({})
        property real room: 0
        // A long ranking, such as a year's twelve months, keeps every row, its rows and type tighter to fit.
        readonly property real tightest: (section.shown || 0) > 10 ? 60 : 80
        readonly property var rows: (section.rows || []).slice(0, Math.min(section.shown || 0, Math.max(1, Math.floor((room - 60) / tightest))))
        readonly property real rowHeight: Math.max(tightest, Math.min(124, (room - 60) / Math.max(1, rows.length)))
        readonly property real thumb: rowHeight * 0.74
        readonly property real scale: Math.min(1, rowHeight / 92)

        implicitHeight: 60 + rows.length * rowHeight

        CardLine {
            baselineAt: 30
            width: pictureList.width
            style: "label"
            color: pictureList.look.muted
            text: pictureList.section.title || ""
        }

        Repeater {
            model: pictureList.rows

            Item {
                id: pictureRow
                required property var modelData
                required property int index
                readonly property real middle: 60 + index * pictureList.rowHeight + pictureList.rowHeight / 2
                readonly property real textLeft: 64 + pictureList.thumb + 30
                readonly property real valueWidth: modelData.value ? pictureList.look.widthOf("label", modelData.value, 32) + 24 : 0
                width: pictureList.width

                CardLine {
                    baselineAt: pictureRow.middle + 13
                    width: 46
                    horizontalAlignment: Text.AlignRight
                    style: "bold"
                    size: 40 * pictureList.scale
                    color: pictureRow.index < 3 ? pictureList.look.accent : pictureList.look.muted
                    text: pictureRow.index + 1
                }

                CardPicture {
                    x: 64
                    y: pictureRow.middle - height / 2
                    width: pictureList.thumb
                    height: pictureList.thumb
                    radius: pictureList.section.round ? pictureList.thumb / 2 : 12
                    art: pictureRow.modelData.art || null
                    counter: pictureList.look
                    tile: pictureList.look.line
                    mark: pictureList.look.dim
                }

                CardLine {
                    x: pictureRow.textLeft
                    baselineAt: pictureRow.modelData.detail ? pictureRow.middle - 2 * pictureList.scale : pictureRow.middle + 16
                    width: pictureList.width - x - pictureRow.valueWidth
                    style: "bold"
                    size: 46 * pictureList.scale
                    color: pictureList.look.text
                    text: pictureRow.modelData.title
                }

                CardLine {
                    visible: !!pictureRow.modelData.detail
                    x: pictureRow.textLeft
                    baselineAt: pictureRow.middle + 40 * pictureList.scale
                    width: pictureList.width - x - pictureRow.valueWidth
                    size: 32 * pictureList.scale
                    color: pictureList.look.muted
                    text: pictureRow.modelData.detail || ""
                }

                CardLine {
                    visible: !!pictureRow.modelData.value
                    baselineAt: pictureRow.middle + 12
                    width: pictureList.width
                    horizontalAlignment: Text.AlignRight
                    style: "label"
                    size: 32
                    color: pictureList.look.muted
                    text: pictureRow.modelData.value || ""
                }
            }
        }
    }

    // A bar a value with every label under it, the largest in the accent with the peak over it.
    component Bars : Item {
        id: bars
        property var look: null
        property var values: []
        property var labels: []
        property string peak: ""
        readonly property real most: Math.max(1, ...values)
        readonly property int hot: RecordCards.peakIndex(values)
        readonly property real gap: 12
        readonly property real barWidth: (width - gap * (values.length - 1)) / Math.max(1, values.length)
        readonly property real barsHeight: height - 70

        Repeater {
            model: bars.values.length

            Item {
                id: bar
                required property int index
                readonly property real value: bars.values[index]
                readonly property real risen: bars.look.easeOut((bars.look.chartIn - index * 0.5 / bars.values.length) / 0.5)
                readonly property real barHeight: (value > 0 ? Math.max(bars.barWidth, value / bars.most * bars.barsHeight) : bars.barWidth / 2) * risen
                readonly property bool hot: index === bars.hot
                readonly property real centre: x + bars.barWidth / 2
                readonly property string label: bars.labels[index] || ""
                x: index * (bars.barWidth + bars.gap)

                Rectangle {
                    y: 70 + bars.barsHeight - bar.barHeight
                    width: bars.barWidth
                    height: bar.barHeight
                    radius: bars.barWidth / 3
                    color: bar.value <= 0 ? bars.look.line : bar.hot ? bars.look.accent : bars.look.dim
                }

                CardLine {
                    x: (bars.barWidth - width) / 2
                    baselineAt: 70 + bars.barsHeight + 46
                    width: bars.barWidth + bars.gap
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideNone
                    style: "pixel"
                    size: bars.look.fit("pixel", bar.label, 24, 14, 1, bars.barWidth + bars.gap)
                    color: bar.hot ? bars.look.accent : bars.look.muted
                    text: bar.label
                }

                CardLine {
                    readonly property real half: bars.look.widthOf("bold", bars.peak, 34) / 2
                    visible: bar.hot && bars.peak !== "" && bar.risen >= 1
                    x: Math.max(half, Math.min(bars.width - half, bar.centre)) - bar.x - width / 2
                    baselineAt: 70 + bars.barsHeight - bar.barHeight - 22
                    width: half * 2 + 4
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideNone
                    style: "bold"
                    size: 34
                    color: bars.look.accent
                    text: bars.peak
                }
            }
        }
    }

    // The values as a filled curve, for the hours of a day: a dot and the peak on the highest, a few hours marked
    // under it.
    component Curve : Item {
        id: curve
        property var look: null
        property var values: []
        property var labels: []
        property string peak: ""
        readonly property real most: Math.max(1, ...values)
        readonly property int hot: RecordCards.peakIndex(values)
        readonly property real chartTop: 70
        readonly property real step: width / Math.max(1, values.length - 1)
        readonly property var points: values.map((value, index) => Qt.point(index * step, height - value / most * (height - chartTop)))
        readonly property real reached: width * look.easeOut(look.chartIn)
        // Through the middle of each pair, so the curve passes near every hour without overshooting.
        readonly property string line: {
            if (points.length === 0) return ""
            let path = "M " + points[0].x + " " + points[0].y
            for (let i = 1; i < points.length; ++i) {
                const middle = (points[i - 1].x + points[i].x) / 2
                path += " C " + middle + " " + points[i - 1].y + " " + middle + " " + points[i].y + " " + points[i].x + " " + points[i].y
            }
            return path
        }

        Item {
            width: curve.reached + 8
            height: curve.height + 8
            clip: true

            Shape {
                width: curve.width
                height: curve.height
                preferredRendererType: Shape.CurveRenderer

                ShapePath {
                    strokeColor: "transparent"
                    fillColor: curve.look.dim
                    PathSvg { path: curve.line + " L " + curve.width + " " + curve.height + " L 0 " + curve.height + " Z" }
                }

                ShapePath {
                    strokeColor: curve.look.accent
                    strokeWidth: 6
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: curve.line }
                }
            }
        }

        Rectangle {
            y: curve.height - 1
            width: curve.width
            height: 2
            color: curve.look.line
        }

        Item {
            readonly property point at: curve.points[curve.hot] || Qt.point(0, 0)
            visible: curve.hot >= 0 && at.x <= curve.reached
            x: at.x
            y: at.y

            Rectangle {
                x: -16
                y: -16
                width: 32
                height: 32
                radius: 16
                color: curve.look.panel
            }

            Rectangle {
                x: -11
                y: -11
                width: 22
                height: 22
                radius: 11
                color: curve.look.accent
            }

            CardLine {
                readonly property real half: curve.look.widthOf("bold", curve.peak, 34) / 2
                x: Math.max(half, Math.min(curve.width - half, parent.at.x)) - parent.at.x - width / 2
                baselineAt: -34
                width: half * 2 + 4
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideNone
                style: "bold"
                size: 34
                color: curve.look.accent
                text: curve.peak
            }
        }

        Repeater {
            model: [0, 6, 12, 18].filter(hour => hour < curve.points.length)

            CardLine {
                required property int modelData
                x: modelData === 0 ? 0 : curve.points[modelData].x - width / 2
                baselineAt: curve.height + 46
                width: modelData === 0 ? implicitWidth : 200
                horizontalAlignment: modelData === 0 ? Text.AlignLeft : Text.AlignHCenter
                elide: Text.ElideNone
                style: "pixel"
                size: 24
                color: curve.look.muted
                text: curve.labels[modelData]
            }
        }
    }

    component TotalBody : Item {
        id: total
        property var look: null
        property var body: ({})
        property bool numberHidden: false
        readonly property real counterTop: body.eyebrow ? 92 : 0
        readonly property Item counter: totalCounter

        implicitHeight: counterTop + totalCounter.implicitHeight - 72

        CardLine {
            visible: !!total.body.eyebrow
            baselineAt: 40
            width: total.width
            style: "label"
            size: 38
            color: total.look.muted
            text: total.body.eyebrow || ""
        }

        Counter {
            id: totalCounter
            y: total.counterTop
            width: total.width
            look: total.look
            value: total.body.counter
            numberHidden: total.numberHidden
        }
    }

    // One thing, large: what it is, its name, a line or two about it, three figures side by side, and the next few
    // after it, small.
    component SpotlightBody : Item {
        id: spotlight
        property var look: null
        property var body: ({})
        readonly property var details: body.details || []
        readonly property var stats: body.stats || []
        readonly property var next: body.next || []
        // The name as large as fits the width, down to a size that still reads as a headline.
        readonly property real nameSize: look.fit("bold", body.name || "", 120, 72, 4, width)
        readonly property real nameBaseline: 40 + nameSize * 1.05
        readonly property real detailsTop: nameBaseline + 64
        readonly property real detailsEnd: detailsTop + (details.length > 0 ? 54 + (details.length - 1) * 48 : 0)
        readonly property real statsTop: detailsEnd + 10
        readonly property real statsEnd: stats.length > 0 ? statsTop + 166 : detailsEnd
        readonly property real nextTop: next.length > 0 ? statsEnd + 20 : statsEnd

        implicitHeight: nextTop + next.length * 54 - 40

        CardLine {
            baselineAt: 40
            width: spotlight.width
            style: "label"
            size: 38
            color: spotlight.look.muted
            text: spotlight.body.eyebrow || ""
        }

        CardLine {
            baselineAt: spotlight.nameBaseline
            width: spotlight.width
            style: "bold"
            size: spotlight.nameSize
            color: spotlight.look.text
            text: spotlight.body.name || ""
        }

        Repeater {
            model: spotlight.details

            Item {
                id: detail
                required property string modelData
                required property int index
                readonly property real baselineY: spotlight.detailsTop + (index === 0 ? 0 : 54 + (index - 1) * 48)
                // A rank such as "#1" in bold, then the rest as plain words.
                readonly property string rank: modelData.startsWith("#") ? modelData.split(" ")[0] : ""
                readonly property real rankWidth: rank ? spotlight.look.widthOf("bold", rank, 38) : 0
                width: spotlight.width

                CardLine {
                    visible: detail.rank !== ""
                    baselineAt: detail.baselineY
                    width: detail.rankWidth + 4
                    elide: Text.ElideNone
                    style: "bold"
                    size: 38
                    color: spotlight.look.accent
                    text: detail.rank
                }

                CardLine {
                    x: detail.rankWidth
                    baselineAt: detail.baselineY
                    width: spotlight.width - x
                    style: detail.index === 0 && !detail.rank ? "bold" : "body"
                    size: detail.index === 0 && !detail.rank ? 44 : 34
                    color: detail.index === 0 && !detail.rank ? spotlight.look.accent : spotlight.look.muted
                    text: detail.rank ? detail.modelData.slice(detail.rank.length) : detail.modelData
                }
            }
        }

        // The figures side by side, each over what it counts, between fine rules.
        Rectangle {
            visible: spotlight.stats.length > 0
            y: spotlight.statsTop - 1
            width: spotlight.width
            height: 2
            color: spotlight.look.rule
        }

        Repeater {
            model: spotlight.stats

            Item {
                id: stat
                required property var modelData
                required property int index
                readonly property real cell: spotlight.width / spotlight.stats.length
                x: index * cell + (index > 0 ? 24 : 0)

                CardLine {
                    baselineAt: spotlight.statsTop + 66
                    width: stat.cell - 40
                    elide: Text.ElideNone
                    style: "bold"
                    size: spotlight.look.fit("bold", stat.modelData.value, 46, 30, 2, stat.cell - 40)
                    color: spotlight.look.accent
                    text: stat.modelData.value
                }

                CardLine {
                    baselineAt: spotlight.statsTop + 102
                    width: stat.cell - 40
                    size: 26
                    color: spotlight.look.muted
                    text: stat.modelData.label
                }
            }
        }

        Rectangle {
            visible: spotlight.stats.length > 0
            y: spotlight.statsTop + 121
            width: spotlight.width
            height: 2
            color: spotlight.look.rule
        }

        Repeater {
            model: spotlight.next

            Item {
                id: nextRow
                required property var modelData
                required property int index
                readonly property real baselineY: spotlight.nextTop + index * 54
                width: spotlight.width

                CardLine {
                    baselineAt: nextRow.baselineY
                    width: 56
                    elide: Text.ElideNone
                    style: "bold"
                    size: 36
                    color: spotlight.look.accent
                    text: nextRow.index + 2
                }

                CardLine {
                    id: nextTitle
                    x: 56
                    baselineAt: nextRow.baselineY
                    width: (spotlight.width - 56) * 0.6
                    style: "bold"
                    size: 36
                    color: spotlight.look.text
                    text: nextRow.modelData.title
                }

                CardLine {
                    x: 56 + Math.min(nextTitle.implicitWidth, nextTitle.width) + 20
                    baselineAt: nextRow.baselineY
                    width: spotlight.width - x
                    size: 32
                    color: spotlight.look.muted
                    text: nextRow.modelData.detail || ""
                }
            }
        }
    }

    // Highlights under a title, one under another: what each is, what it was, how much, and the song or artist behind
    // it. Rows grow with the room, to half again their size, their pictures and figures with them.
    component FactsBody : Item {
        id: facts
        property var look: null
        property var body: ({})
        property real room: 0
        readonly property var list: body.facts || []
        readonly property real grow: Math.max(1, Math.min(1.5, (room - 80) / (Math.max(1, list.length) * 172)))

        implicitHeight: 80 + list.length * 172 * grow

        CardLine {
            baselineAt: 40
            width: facts.width
            style: "label"
            size: 38
            color: facts.look.muted
            text: facts.body.title || ""
        }

        Repeater {
            model: facts.list

            Item {
                id: fact
                required property var modelData
                required property int index
                readonly property real g: facts.grow
                readonly property real thumb: 128 * g
                readonly property var faces: modelData.faces || []
                readonly property real face: 92 * g
                readonly property real textLeft: modelData.art ? thumb + 32
                                                : faces.length > 0 ? face + face * 0.62 * (faces.length - 1) + 32 : 0
                readonly property real detailWidth: modelData.detail ? facts.look.widthOf("body", modelData.detail, 32) + 32 : 0
                readonly property real valueRoom: width - textLeft - detailWidth
                y: 80 + index * 172 * g
                width: facts.width

                Rectangle {
                    visible: fact.index > 0
                    y: -1
                    width: fact.width
                    height: 2
                    color: facts.look.rule
                }

                CardPicture {
                    visible: !!fact.modelData.art
                    y: 28 * fact.g + 8
                    width: fact.thumb
                    height: fact.thumb
                    radius: fact.modelData.art && fact.modelData.art.artist ? fact.thumb / 2 : 16
                    art: fact.modelData.art || null
                    counter: facts.look
                    tile: facts.look.line
                    mark: facts.look.dim
                }

                // Without a picture of its own, its artists' faces overlapping.
                Repeater {
                    model: fact.modelData.art ? [] : fact.faces

                    Item {
                        required property var modelData
                        required property int index
                        x: index * fact.face * 0.62
                        y: 28 * fact.g + 8 + (fact.thumb - fact.face) / 2
                        width: fact.face
                        height: fact.face

                        CardPicture {
                            anchors.fill: parent
                            radius: width / 2
                            art: parent.modelData
                            counter: facts.look
                            tile: facts.look.line
                            mark: facts.look.dim
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: "transparent"
                            border.width: 6
                            border.color: facts.look.panel
                        }
                    }
                }

                CardLine {
                    x: fact.textLeft
                    baselineAt: 58 * fact.g
                    width: fact.width - x
                    style: "label"
                    size: 30 * fact.g
                    color: facts.look.muted
                    text: fact.modelData.label
                }

                CardLine {
                    x: fact.textLeft
                    baselineAt: 142 * fact.g
                    width: fact.valueRoom
                    style: "bold"
                    size: facts.look.fit("bold", fact.modelData.value, 76 * fact.g, 44, 2, fact.valueRoom)
                    color: facts.look.accent
                    text: fact.modelData.value
                }

                CardLine {
                    visible: !!fact.modelData.detail
                    baselineAt: 142 * fact.g
                    width: fact.width
                    horizontalAlignment: Text.AlignRight
                    size: 32
                    color: facts.look.muted
                    text: fact.modelData.detail || ""
                }
            }
        }
    }

    // A chart under a number, the largest marked, with the song on repeat in the busiest stretch.
    component MetersBody : Item {
        id: meters
        property var look: null
        property var body: ({})
        property real room: 0
        readonly property var repeat: body.repeat || null
        readonly property real chartTop: metersCounter.implicitHeight
        readonly property real chartHeight: Math.max(240, Math.min(760, room - chartTop - 80 - (repeat ? 260 : 0)))
        readonly property real repeatTop: chartTop + chartHeight + 110

        implicitHeight: repeat ? repeatTop + 150 : chartTop + chartHeight + 80

        Counter {
            id: metersCounter
            width: meters.width
            look: meters.look
            value: meters.body.counter
        }

        Curve {
            visible: (meters.body.values || []).length > 12
            y: meters.chartTop
            width: meters.width
            height: meters.chartHeight
            look: meters.look
            values: visible ? meters.body.values : []
            labels: meters.body.labels || []
            peak: meters.body.peak || ""
        }

        Bars {
            visible: (meters.body.values || []).length <= 12
            y: meters.chartTop
            width: meters.width
            height: meters.chartHeight
            look: meters.look
            values: visible ? meters.body.values : []
            labels: meters.body.labels || []
            peak: meters.body.peak || ""
        }

        Item {
            visible: !!meters.repeat
            y: meters.repeatTop
            width: meters.width

            CardPicture {
                width: 150
                height: 150
                radius: 16
                art: meters.repeat ? meters.repeat.art : null
                counter: meters.look
                tile: meters.look.line
                mark: meters.look.dim
            }

            CardLine {
                x: 186
                baselineAt: 46
                width: meters.width - x
                style: "label"
                size: 32
                color: meters.look.muted
                text: meters.body.repeatLabel || ""
            }

            CardLine {
                x: 186
                baselineAt: 112
                width: meters.width - x
                style: "bold"
                size: 56
                color: meters.look.accent
                text: meters.repeat ? meters.repeat.title : ""
            }

            CardLine {
                x: 186
                baselineAt: 158
                width: meters.width - x
                size: 34
                color: meters.look.muted
                text: meters.repeat ? meters.repeat.detail : ""
            }
        }
    }

    component NamesBody : Item {
        property var look: null
        property var body: ({})
        property real room: 0

        implicitHeight: 20 + names.implicitHeight

        NameList {
            id: names
            y: 20
            width: parent.width
            look: parent.look
            section: parent.body.section
            room: parent.room - 20
            values: true
        }
    }

    // Everything at once: the minutes, both top lists side by side, and a few facts along a line.
    component SummaryBody : Item {
        id: summary
        property var look: null
        property var body: ({})
        readonly property var counter: body.counter || ({})
        readonly property string minutes: RecordCards.count(counter.value || 0)
        readonly property real numberWidth: look.widthOf("light", minutes, 150)
        // The minutes, large, with what they are beside them where they fit.
        readonly property bool unitBeside: numberWidth + 24 + look.widthOf("bold", counter.unit || "", 40) <= width
        readonly property real listsTop: (unitBeside ? 120 : 172) + 56
        readonly property real column: (width - 48) / 2
        readonly property real factsTop: listsTop + Math.max(listA.implicitHeight, listB.implicitHeight) + 32
        readonly property var facts: body.facts || []

        implicitHeight: factsTop + (facts.length > 0 ? 130 : 0)

        CardLine {
            baselineAt: 120
            width: summary.width
            elide: Text.ElideNone
            style: "light"
            size: 150
            color: summary.look.text
            text: summary.minutes
        }

        CardLine {
            x: summary.unitBeside ? summary.numberWidth + 24 : 0
            baselineAt: summary.unitBeside ? 120 : 172
            width: summary.width - x
            style: "bold"
            size: 40
            color: summary.look.accent
            text: summary.counter.unit || ""
        }

        NameList {
            id: listA
            y: summary.listsTop
            width: summary.column
            look: summary.look
            section: summary.body.a
            room: 56 + (summary.body.a ? summary.body.a.shown : 0) * 66
        }

        NameList {
            id: listB
            x: summary.column + 48
            y: summary.listsTop
            width: summary.column
            look: summary.look
            section: summary.body.b
            room: 56 + (summary.body.b ? summary.body.b.shown : 0) * 66
        }

        Rectangle {
            visible: summary.facts.length > 0
            y: summary.factsTop - 1
            width: summary.width
            height: 2
            color: summary.look.rule
        }

        Repeater {
            model: summary.facts

            Item {
                id: summaryFact
                required property var modelData
                required property int index
                readonly property real cell: summary.width / summary.facts.length
                x: index * cell

                CardLine {
                    baselineAt: summary.factsTop + 56
                    width: summaryFact.cell - 24
                    style: "label"
                    size: 26
                    color: summary.look.muted
                    text: summaryFact.modelData.label
                }

                CardLine {
                    baselineAt: summary.factsTop + 110
                    width: summaryFact.cell - 24
                    style: "bold"
                    size: summary.look.fit("bold", summaryFact.modelData.value, 44, 28, 2, summaryFact.cell - 24)
                    color: summary.look.accent
                    text: summaryFact.modelData.value
                }
            }
        }
    }

    // A ranked list with pictures, under a number.
    component RowsBody : Item {
        property var look: null
        property var body: ({})
        property real room: 0

        implicitHeight: rowsCounter.implicitHeight + rowsList.implicitHeight

        Counter {
            id: rowsCounter
            width: parent.width
            look: parent.look
            value: parent.body.counter
        }

        PictureList {
            id: rowsList
            y: rowsCounter.implicitHeight
            width: parent.width
            look: parent.look
            section: parent.body.section
            room: parent.room - y
        }
    }

    // How far a milestone is along, as a segmented bar.
    component ProgressBody : Item {
        id: progressBody
        property var look: null
        property var body: ({})
        readonly property real barTop: progressCounter.implicitHeight

        implicitHeight: barTop + 140

        Counter {
            id: progressCounter
            width: progressBody.width
            look: progressBody.look
            value: progressBody.body.counter
        }

        Repeater {
            model: 20

            Rectangle {
                required property int index
                readonly property real segmentWidth: (progressBody.width - 10 * 19) / 20
                x: index * (segmentWidth + 10)
                y: progressBody.barTop
                width: segmentWidth
                height: 48
                radius: 8
                color: index < Math.floor((progressBody.body.fraction || 0) * 20) ? progressBody.look.accent : progressBody.look.dim
            }
        }

        CardLine {
            baselineAt: progressBody.barTop + 130
            width: progressBody.width
            size: 38
            color: progressBody.look.muted
            text: progressBody.body.label || ""
        }
    }

    // One card at a story's size. Its words are measured first, so the whole card sits balanced: a photo across the
    // top grows to meet them, framed art takes the room left over them, and anything else is centred with them.
    component RecordCard : Item {
        id: face
        property var card: ({})
        // Whether its pictures hold back the show; the copy that goes out doesn't.
        property bool counted: true
        property int loading: 0
        // In the story, the seconds it has been shown, which its parts come in by, as on the phone. Anywhere else,
        // and in the copy that goes out, it's drawn at rest.
        property bool live: false
        property real time: 0

        readonly property var body: card.body || ({})
        readonly property var art: card.art || []
        readonly property var colours: root.coloursOf(card)
        readonly property color panel: colours.panel
        readonly property color accent: colours.accent
        readonly property color text: colours.text
        readonly property color muted: colours.muted
        readonly property color line: colours.line
        readonly property color dim: colours.dim
        readonly property color rule: Qt.alpha(text, 0.13)
        readonly property var lead: root.leadOf(card)
        // Without a tone its colour is its art's, which holds the show back until it's read.
        readonly property string artKey: card.tone >= 0 ? "" : root.leadKey(lead)
        readonly property bool waitingForColour: artKey !== "" && !(artKey in root.artTones)
        property bool countedColour: false

        function readColour() {
            if (waitingForColour && ground.picture.artSettled) toneReader.read(artKey, ground.picture.artUrl)
            if (waitingForColour === countedColour) return
            countedColour = waitingForColour
            root.countLoading(face, countedColour ? 1 : -1)
        }

        onWaitingForColourChanged: readColour()
        Component.onCompleted: readColour()
        Component.onDestruction: if (countedColour) root.countLoading(face, -1)
        Connections {
            target: ground.picture
            function onArtSettledChanged() { face.readColour() }
        }

        readonly property FontMetrics boldMetrics: FontMetrics { font.family: "Space Grotesk"; font.weight: Font.Bold; font.pixelSize: 100 }
        readonly property FontMetrics lightMetrics: FontMetrics { font.family: "Space Grotesk"; font.weight: Font.Light; font.pixelSize: 100 }
        readonly property FontMetrics labelMetrics: FontMetrics { font.family: "Space Grotesk"; font.weight: Font.Medium; font.pixelSize: 100 }
        readonly property FontMetrics bodyMetrics: FontMetrics { font.family: "IBM Plex Sans"; font.pixelSize: 100 }
        readonly property FontMetrics pixelMetrics: FontMetrics { font.family: "Silkscreen"; font.pixelSize: 100 }

        function widthOf(style, text, size) {
            const metrics = ({ bold: boldMetrics, light: lightMetrics, label: labelMetrics, body: bodyMetrics, pixel: pixelMetrics })[style]
            return metrics.advanceWidth(String(text)) * size / 100
        }

        function fit(style, text, largest, smallest, step, room) {
            let size = largest
            while (size > smallest && widthOf(style, text, size) > room) size -= step
            return size
        }

        // A story's buttons cover its top and bottom, as do a phone's, so words keep clear of them; art can run behind.
        readonly property real wordsTopLimit: 250
        readonly property real artTopLimit: 130
        readonly property real footerBottom: height - 280
        // The foot sits in the same place on every card; everything else is laid out above it.
        readonly property real wordsBottom: footerBottom - 156
        // The opening card's minutes, under bands of the covers and faces they went to.
        readonly property bool banded: body.kind === "total" && ((body.covers || []).length > 0 || (body.faces || []).length > 0)
        readonly property bool spotlight: body.kind === "spotlight"
        readonly property bool cluster: body.kind === "summary" && art.length > 1
        readonly property bool photo: art.length > 0 && !spotlight && !cluster
        readonly property real room: photo ? wordsBottom - 560 : wordsBottom - wordsTopLimit
        readonly property real wordsHeight: words.item ? words.item.implicitHeight : 0
        // Where the words leave too little room for the summary's covers, the covers give way to them; a spotlight's
        // picture is the point of its card, so it keeps at least its smallest size.
        readonly property bool framed: spotlight || (cluster && wordsBottom - artTopLimit - 60 - wordsHeight >= 300)
        readonly property string covers: spotlight && art.length > 1 ? body.covers : cluster ? "cluster" : ""
        // Each arrangement's height for its width.
        readonly property real shape: covers === "fan" ? 0.72 : covers === "cluster" ? 0.9 : 1
        readonly property real frameHeight: Math.max(300, Math.min(wordsBottom - artTopLimit - 60 - wordsHeight,
                                                                   Math.min(spotlight ? 920 : 828, (covers === "fan" ? 1080 : 920) * shape)))
        readonly property real frameWidth: frameHeight / shape
        // The art a little above the middle of the space over the words.
        readonly property real frameTop: artTopLimit + Math.max(0, wordsBottom - artTopLimit - frameHeight - 60 - wordsHeight) / 2 * 0.6
        readonly property real wordsTop: photo ? Math.max(wordsBottom - wordsHeight, 560)
                                       : framed || banded ? wordsBottom - wordsHeight
                                       : wordsTopLimit + Math.max(0, wordsBottom - wordsTopLimit - wordsHeight) / 2
        readonly property real photoBottom: wordsTop - 30
        // Three or four bands, filling the space over the words.
        readonly property real bandsRoom: wordsTop - 90 - wordsTopLimit
        readonly property int bandRows: bandsRoom >= 4 * 230 + 3 * 28 ? 4 : 3
        readonly property real bandSize: Math.max(140, Math.min(320, (bandsRoom - (bandRows - 1) * 28) / bandRows))

        function easeOut(t) {
            const left = 1 - Math.max(0, Math.min(1, t))
            return 1 - left * left * left
        }
        // How far in a card's art is, and each row of its words, from 0 to 1.
        readonly property real artIn: live && !banded ? easeOut(time / 0.6) : 1
        function rowIn(index) {
            return easeOut((time - 0.35 - index * 0.12) / 0.45)
        }
        // How far the framed covers have opened or arrived, and how far a chart has grown, as the phone's.
        readonly property real artSpread: live ? Math.max(0, Math.min(1, time / 1.1)) : 1
        function coverIn(index) {
            return easeOut((artSpread - index * 0.12) / 0.4)
        }
        readonly property real chartIn: live ? Math.max(0, Math.min(1, (time - 0.6) / 1.1)) : 1
        // The top and foot of each row of the words, for them to come in one after another.
        property var wordRows: []
        function rowsOf(item) {
            const tops = []
            const collect = (parent, depth) => {
                for (const child of parent.children) {
                    if (!child.visible || child.height <= 0) continue
                    tops.push(child.mapToItem(item, 0, 0).y)
                    if (depth < 2) collect(child, depth + 1)
                }
            }
            collect(item, 0)
            // The outer rows reach past the words' height, which lines hang over by their descent.
            const breaks = [-60]
            for (const top of tops.filter(top => top > 0 && top < item.implicitHeight).sort((a, b) => a - b))
                if (top - Math.max(0, breaks[breaks.length - 1]) >= 24) breaks.push(top)
            breaks.push(item.implicitHeight + 60)
            return breaks.slice(1).map((foot, index) => ({ top: breaks[index], foot: foot }))
        }
        onLiveChanged: wordRows = live && !banded && words.item ? rowsOf(words.item) : []

        width: 1080
        height: 1920

        Ground {
            id: ground
            anchors.fill: parent
            panel: face.panel
            art: face.lead
            counter: face
            grooves: cardGrooves
        }

        // A photo across the top, or four in a grid, ending in a curve as the ground rises at the sides.
        Item {
            id: photoArea
            visible: face.photo
            width: face.width
            height: Math.max(1, face.photoBottom)
            opacity: face.artIn
            scale: 0.94 + 0.06 * face.artIn
            layer.enabled: visible
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: curveMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }

            Repeater {
                model: face.photo ? (face.art.length >= 4 ? 4 : 1) : 0

                CardPicture {
                    required property int index
                    readonly property bool grid: face.art.length >= 4
                    x: grid ? (index % 2) * (width + 6) : 0
                    y: grid ? Math.floor(index / 2) * (height + 6) : 0
                    width: grid ? (photoArea.width - 6) / 2 : photoArea.width
                    height: grid ? (photoArea.height - 6) / 2 : photoArea.height
                    art: face.art[index]
                    counter: face
                    tile: face.line
                    mark: face.dim
                }
            }
        }

        Shape {
            id: curveMask
            visible: false
            width: photoArea.width
            height: photoArea.height
            layer.enabled: true
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                fillColor: "white"
                strokeColor: "transparent"
                startX: 0
                startY: 0
                PathLine { x: curveMask.width; y: 0 }
                PathLine { x: curveMask.width; y: curveMask.height - 90 }
                PathQuad { x: 0; y: curveMask.height - 90; controlX: curveMask.width / 2; controlY: curveMask.height + 90 }
                PathLine { x: 0; y: 0 }
            }
        }

        // Framed art: covers fanned like a hand of cards, a three-by-three mosaic, a cluster, or one picture cut out of
        // the ground, an artist's round.
        Item {
            id: frameArea
            visible: face.framed
            x: (face.width - face.frameWidth) / 2
            y: face.frameTop
            width: face.frameWidth
            height: face.frameHeight
            opacity: face.artIn
            scale: 0.94 + 0.06 * face.artIn

            CardPicture {
                visible: face.framed && face.covers === ""
                anchors.fill: parent
                radius: face.art.length > 0 && face.art[0].artist ? width / 2 : 32
                art: face.covers === "" && face.framed ? face.art[0] : null
                counter: face
                tile: face.line
                mark: face.dim
            }

            // From a point below them, the first upright in the middle and in front.
            Repeater {
                model: face.framed && face.covers === "fan" ? face.art.slice(0, 5) : []

                Item {
                    id: fanCover
                    required property var modelData
                    required property int index
                    readonly property real turn: [0, -10, 10, -19, 19][index]
                    readonly property real size: frameArea.width * 0.5
                    x: (frameArea.width - size) / 2
                    y: frameArea.height * 0.08
                    z: -Math.abs(turn)
                    width: size
                    height: size
                    transform: Rotation {
                        origin.x: fanCover.size / 2
                        origin.y: fanCover.size * 2.4 - frameArea.height * 0.08
                        angle: fanCover.turn * face.easeOut(face.artSpread)
                    }

                    RectangularShadow {
                        anchors.fill: parent
                        radius: 16
                        blur: 28
                        offset.y: 10
                        color: "#66000000"
                    }

                    CardPicture {
                        anchors.fill: parent
                        radius: 16
                        art: fanCover.modelData
                        counter: face
                        tile: face.line
                        mark: face.dim
                    }
                }
            }

            // The first across two by two at the top left, the next two down its right, the rest along the foot.
            Repeater {
                model: face.framed && face.covers === "mosaic" ? face.art.slice(0, 6) : []

                CardPicture {
                    required property var modelData
                    required property int index
                    readonly property real unit: (frameArea.width - 28) / 3
                    readonly property var cell: [[0, 0], [2, 0], [2, 1], [0, 2], [1, 2], [2, 2]][index]
                    readonly property int span: index === 0 ? 2 : 1
                    x: cell[0] * (unit + 14)
                    y: cell[1] * (unit + 14)
                    width: unit * span + 14 * (span - 1)
                    height: width
                    radius: 18
                    opacity: face.coverIn(index)
                    scale: 0.85 + 0.15 * opacity
                    art: modelData
                    counter: face
                    tile: face.line
                    mark: face.dim
                }
            }

            // Laid over one another at a slight turn, the number one largest at the top left and in front.
            Repeater {
                model: face.framed && face.covers === "cluster" ? face.art.slice(0, 5) : []

                Item {
                    id: clusterCover
                    required property var modelData
                    required property int index
                    // Where each sits and how large, in widths of the cluster, and how far it's turned.
                    readonly property var spot: [[0.02, 0.02, 0.52, -3], [0.48, 0.08, 0.40, 4], [0.08, 0.52, 0.34, 3],
                                                 [0.38, 0.50, 0.30, -5], [0.64, 0.48, 0.34, 2]][index]
                    x: spot[0] * frameArea.width
                    y: spot[1] * frameArea.width
                    z: index === 0 ? 10 : index
                    width: spot[2] * frameArea.width
                    height: width
                    rotation: spot[3]
                    opacity: face.coverIn(index)
                    scale: 0.85 + 0.15 * opacity

                    RectangularShadow {
                        anchors.fill: parent
                        radius: 16
                        blur: 28
                        offset.y: 10
                        color: "#66000000"
                    }

                    CardPicture {
                        anchors.fill: parent
                        radius: 16
                        art: clusterCover.modelData
                        counter: face
                        tile: face.line
                        mark: face.dim
                    }
                }
            }
        }

        Bands {
            visible: face.banded
            y: face.wordsTopLimit
            width: face.width
            rows: face.bandRows
            size: face.bandSize
            covers: face.body.covers || []
            faces: face.body.faces || []
            seconds: face.live ? face.time : 0
            opacity: face.live ? Math.min(1, face.time / 0.6) : 1
            ring: face.panel
            tile: face.line
            mark: face.dim
            counter: face
        }

        Loader {
            id: words
            x: 80
            y: face.wordsTop
            width: face.width - 160
            opacity: face.live && face.banded ? Math.max(0, Math.min(1, (face.time - 3.2) / 0.8)) : 1
            sourceComponent: ({
                total: totalBody, spotlight: spotlightBody, facts: factsBody, meters: metersBody,
                names: namesBody, summary: summaryBody, rows: rowsBody, progress: progressBody
            })[face.body.kind] || null
        }

        // A row at a time, each easing up into place.
        Repeater {
            model: face.wordRows

            ShaderEffectSource {
                required property var modelData
                required property int index
                readonly property real reveal: face.rowIn(index)
                x: words.x
                y: words.y + modelData.top + (1 - reveal) * 28
                width: words.width
                height: modelData.foot - modelData.top
                opacity: reveal
                sourceItem: words.item
                hideSource: true
                sourceRect: Qt.rect(0, modelData.top, width, height)
            }
        }

        // The opening number: large over the bands, drifting, then settling into its place in the words.
        CardLine {
            id: openingNumber
            readonly property Item counter: face.banded && words.item ? words.item.counter : null
            readonly property real large: 2.2
            readonly property real t: face.time
            readonly property real settle: {
                const k = Math.max(0, Math.min(1, (t - 2.4) / 1.4))
                return k < 0.5 ? 4 * k * k * k : 1 - Math.pow(-2 * k + 2, 3) / 2
            }
            readonly property real startX: 20 - Math.min(t, 2.4) * 14
            readonly property real startBaseline: face.wordsTopLimit + (face.bandRows * face.bandSize + (face.bandRows - 1) * 28) / 2
                                                  + size * large * 0.36
            readonly property real endBaseline: counter ? face.wordsTop + words.item.counterTop + counter.numberBaseline : 0
            readonly property real grow: large + (1 - large) * settle
            visible: face.live && !!counter
            transformOrigin: Item.TopLeft
            scale: grow
            x: startX + (80 - startX) * settle
            y: startBaseline + (endBaseline - startBaseline) * settle - baselineOffset * grow
            width: face.width
            elide: Text.ElideNone
            style: "light"
            size: counter ? counter.size : 0
            color: face.text
            text: counter ? counter.number : ""
        }

        Component { id: totalBody; TotalBody { look: face; body: face.body; numberHidden: face.live && face.banded } }
        Component { id: spotlightBody; SpotlightBody { look: face; body: face.body } }
        Component { id: factsBody; FactsBody { look: face; body: face.body; room: face.room } }
        Component { id: metersBody; MetersBody { look: face; body: face.body; room: face.room } }
        Component { id: namesBody; NamesBody { look: face; body: face.body; room: face.room } }
        Component { id: summaryBody; SummaryBody { look: face; body: face.body } }
        Component { id: rowsBody; RowsBody { look: face; body: face.body; room: face.room } }
        Component { id: progressBody; ProgressBody { look: face; body: face.body } }

        // The cat with its cassette, and the period across from it, the same at the foot of every card.
        Image {
            x: 74
            y: face.footerBottom - 96
            width: 96
            height: 96
            source: "qrc:/qt/qml/CassetteCat/assets/02-black-cat-cassette.png"
            sourceSize: Qt.size(192, 192)
            smooth: true
            mipmap: true
        }

        CardLine {
            x: 200
            baselineAt: face.footerBottom - 36
            width: face.width - 80 - x
            horizontalAlignment: Text.AlignRight
            style: "pixel"
            color: face.accent
            text: face.card.label || ""
        }
    }

    // The opening card's bands, as the phone's: covers and faces in turn, each running the other way to the one above,
    // the faces overlapping in rings of the card's colour.
    component Bands : Item {
        id: bands
        property var covers: []
        property var faces: []
        property int rows: 3
        property real size: 200
        property real seconds: 0
        property color ring: "black"
        property color tile: "#333333"
        property color mark: "#555555"
        property var counter: null

        height: rows * size + (rows - 1) * 28

        Repeater {
            model: bands.rows

            Item {
                id: band
                required property int index
                readonly property bool round: index % 2 === 1
                readonly property var art: round ? bands.faces : bands.covers
                readonly property real step: round ? bands.size * 0.82 : bands.size + 28
                readonly property real period: step * art.length
                // A second band of a kind starts half its art along, so the same picture isn't above itself.
                readonly property int from: Math.floor(index / 2) * Math.floor(art.length / 2)
                readonly property real moved: bands.seconds * 26 * (round ? 1 : -1) + index * step / 2
                readonly property real shift: period > 0 ? ((moved % period) + period) % period : 0
                y: index * (bands.size + 28)
                width: bands.width
                height: bands.size

                // A whole run repeats across the card and past both edges, so it wraps without a seam.
                Repeater {
                    model: band.art.length > 0 ? Math.ceil((bands.width + band.period) / band.step) + 1 : 0

                    Item {
                        required property int index
                        x: band.shift - band.period + index * band.step
                        width: bands.size
                        height: bands.size

                        CardPicture {
                            anchors.fill: parent
                            radius: band.round ? width / 2 : 22
                            art: band.art[(index + band.from) % band.art.length]
                            counter: bands.counter
                            tile: bands.tile
                            mark: bands.mark
                        }

                        Rectangle {
                            visible: band.round
                            anchors.fill: parent
                            radius: width / 2
                            color: "transparent"
                            border.width: 6
                            border.color: bands.ring
                        }
                    }
                }
            }
        }
    }

    // Rows of covers sliding past, each the other way to the one above, tilted a little and fading out at the foot.
    component CoverWall : Item {
        id: wall
        property var covers: []
        property real shift: 0
        readonly property real coverSize: 128
        readonly property real gap: 10
        // Enough covers a row and rows to fill the wall whichever way it's turned.
        readonly property int across: Math.ceil(Math.hypot(width, height) / (coverSize + gap))
        readonly property real span: (coverSize + gap) * across

        clip: true

        NumberAnimation on shift {
            from: 0
            to: 1
            duration: 40000
            loops: Animation.Infinite
            running: wall.visible && wall.covers.length > 0 && !root.calm
        }

        // The covers themselves fade out, so the page's ground shows through at the foot, as on the phone.
        Item {
            anchors.fill: parent
            layer.enabled: true
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: wallFade
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }

            // A loop wide, so each row's second turn of covers is always on the wall as its first slides off.
            Column {
                anchors.centerIn: parent
                width: wall.span
                spacing: wall.gap
                rotation: -8
                scale: 1.2

                Repeater {
                    model: wall.covers.length > 0 ? Math.ceil(wall.across * 0.7) : 0

                    Row {
                        id: wallRow
                        required property int index
                        // Each row its own turn of the covers, repeated so its slide loops without a seam.
                        readonly property var turn: Array.from({ length: wall.across }, (_, i) => wall.covers[(index * 6 + i) % wall.covers.length])
                        x: index % 2 === 0 ? -wall.shift * wall.span : (wall.shift - 1) * wall.span
                        spacing: wall.gap

                        Repeater {
                            model: wallRow.turn.concat(wallRow.turn)

                            CardPicture {
                                required property var modelData
                                width: wall.coverSize
                                height: wall.coverSize
                                radius: 14
                                art: ({ track: modelData })
                                counter: introCounter
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            id: wallFade
            anchors.fill: parent
            visible: false
            layer.enabled: true
            gradient: Gradient {
                GradientStop { position: 0.55; color: "white" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }
    }

    QtObject {
        id: introCounter
        property int loading: 0
        readonly property bool counted: true
    }

    // The title page shows the year's top albums, then the covers of the songs in the set, one a cover.
    readonly property var introCovers: {
        if (!show) return []
        const covers = []
        const seen = new Set()
        const add = art => {
            // Songs only heard on the phone have no file here, so no cover; the wall leaves them out.
            if (!art || art.artist || !art.track || (!art.track.filePath && !art.track.artworkUrl)) return
            const key = (art.track.album || "") + "\u001f" + (art.track.artist || "")
            if (seen.has(key)) return
            seen.add(key)
            covers.push(art.track)
        }
        wall.forEach(track => add({ track: track }))
        cards.forEach(card => {
            const body = card.body || {}
            ;(card.art || []).forEach(add)
            ;(body.facts || []).forEach(fact => add(fact.art))
            if (body.repeat) add(body.repeat.art)
            add({ track: card.song })
        })
        return covers.slice(0, 24)
    }

    // Rounds a card's corners where it's shown and in the image that goes out.
    Rectangle {
        id: cornerMask
        width: 1080
        height: 1920
        radius: 54
        visible: false
        layer.enabled: true
    }

    contentItem: Item {
        id: content
        focus: true

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Left) root.step(-1)
            else if (event.key === Qt.Key_Right) root.step(1)
            else if (event.key === Qt.Key_Space && root.stage === "story") root.paused = !root.paused
            else if ((event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && root.stage === "intro") root.start()
            else return
            event.accepted = true
        }


        // The title page's and the last page's grounds share theirs, drawn once at the window's size.
        Grooves {
            id: pageGrooves
            anchors.fill: parent
            visible: false
            layer.enabled: true
        }

        // The title page: the year's covers drifting past, the title, and a button to play.
        Item {
            id: intro
            anchors.fill: parent
            visible: root.stage === "intro"

            Ground {
                anchors.fill: parent
                panel: root.panelOf(root.cards[0])
                art: root.introCovers.length > 0 ? { track: root.introCovers[0] } : null
                counter: introCounter
                grooves: pageGrooves
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.start()
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                CoverWall {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    covers: root.introCovers
                }

                Label {
                    Layout.leftMargin: 48
                    Layout.rightMargin: 48
                    text: qsTr("Cassette Rewind")
                    color: Qt.alpha("white", 0.8)
                    font.family: "Silkscreen"
                    font.pixelSize: 16
                }

                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 48
                    Layout.rightMargin: 48
                    Layout.topMargin: 12
                    text: root.heading
                    color: "white"
                    font.family: "Space Grotesk"
                    font.weight: Font.Bold
                    font.pixelSize: 52
                    lineHeight: 56
                    lineHeightMode: Text.FixedHeight
                    wrapMode: Text.WordWrap
                }

                AbstractButton {
                    id: startButton
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 40
                    Layout.bottomMargin: 48
                    implicitWidth: 72
                    implicitHeight: 72
                    text: qsTr("Start Rewind")
                    focusPolicy: Qt.StrongFocus
                    onClicked: root.start()

                    background: Rectangle {
                        radius: 36
                        color: "white"
                        border.width: startButton.visualFocus ? 3 : 0
                        border.color: root.appWindow.recordRed
                    }

                    contentItem: Item {
                        LucideIcon {
                            anchors.centerIn: parent
                            anchors.horizontalCenterOffset: 2
                            width: 30
                            height: 30
                            icon: "play"
                            color: "black"
                        }
                    }
                }
            }
        }

        // The last page's ground: the picked card's own, darkened, a newly picked one fading in over the last.
        Item {
            id: endGround
            anchors.fill: parent
            visible: root.stage === "end"
            property int under: 0
            property int fadingIn: 0

            Connections {
                target: root
                function onPickedChanged() {
                    if (root.stage === "end" && root.opened) {
                        // Picked again mid-fade, the one fading in settles at once and the new one fades over it.
                        if (pickedFade.running) endGround.under = endGround.fadingIn
                        endGround.fadingIn = root.picked
                        pickedFade.restart()
                    } else {
                        pickedFade.stop()
                        endGround.under = root.picked
                    }
                }
            }

            Ground {
                anchors.fill: parent
                panel: root.panelOf(root.shownCards[endGround.under])
                art: root.leadOf(root.shownCards[endGround.under])
                counter: introCounter
                grooves: pageGrooves
            }

            Ground {
                id: pickedGround
                anchors.fill: parent
                opacity: 0
                visible: opacity > 0
                panel: root.panelOf(root.shownCards[root.picked])
                art: root.leadOf(root.shownCards[root.picked])
                counter: introCounter
                grooves: pageGrooves
            }

            NumberAnimation {
                id: pickedFade
                target: pickedGround
                property: "opacity"
                from: 0
                to: 1
                duration: 450
                onFinished: {
                    endGround.under = root.picked
                    pickedGround.opacity = 0
                }
            }

            Rectangle {
                anchors.fill: parent
                color: Qt.alpha("black", 0.35)
            }
        }

        // The story's slot under its controls, and the last page's between its title and its actions.
        Item {
            id: storySlot
            y: 72
            width: parent.width
            height: parent.height - 72 - 24
        }

        Item {
            id: deck
            anchors.fill: parent
            // Under the title page, which hides the cards drawn ahead there.
            z: root.stage === "intro" ? -1 : 0

            // The card leaving sinks back and fades as the next slides over it; on the last page, the cards either
            // side sit back a little, so the one picked stands out.
            Repeater {
                id: deckRepeater
                model: root.shownCards

                Loader {
                    id: deckCard
                    required property var modelData
                    required property int index
                    readonly property bool inStory: root.stage === "story"
                    readonly property real away: index - (inStory ? root.position : root.pickPosition)
                    readonly property real depth: Math.min(1, Math.abs(away))
                    // A slow push in while the card is shown.
                    readonly property real push: root.calm ? 0 : index === root.current ? root.progress : index === root.leaving ? root.leavingPush : 0
                    width: 1080
                    height: 1920
                    asynchronous: true
                    sourceComponent: RecordCard {
                        card: deckCard.modelData
                        live: !root.calm && deckCard.inStory && (deckCard.index === root.current || deckCard.index === root.leaving)
                        time: (deckCard.index === root.current ? root.progress : root.leavingPush) * root.cardMs / 1000
                    }
                    Accessible.role: Accessible.Graphic
                    Accessible.name: RecordCards.spoken(modelData)
                    onLoaded: root.cardsBuilt++
                    Component.onDestruction: if (status === Loader.Ready) root.cardsBuilt--
                    // Every card is drawn once ahead and keeps its layer, so none flashes in as the show moves on;
                    // in the story the ones ahead wait off to the right.
                    visible: inStory ? away > -1 && away < 3 : root.stage === "intro" || Math.abs(away) < 3
                    readonly property bool fading: inStory && root.calm
                    x: root.cardCentre.x - width / 2 + (fading ? 0
                                                        : inStory ? (away >= 0 ? away * deck.width : away * deck.width * 0.2)
                                                        : away * (width * root.cardScale + 24))
                    y: root.cardCentre.y - height / 2
                    z: inStory ? index : -Math.abs(away)
                    scale: root.cardScale * (fading ? 1 : inStory ? (away >= 0 ? 1 : 1 - 0.1 * depth) + 0.04 * push : 1 - 0.12 * depth)
                    opacity: fading ? (away >= 0 ? 1 - depth : 1)
                           : inStory ? (away >= 0 ? 1 : 1 - 0.6 * depth) : 1 - 0.4 * depth
                    layer.enabled: true
                    layer.smooth: true
                    layer.mipmap: true
                    // A full-size card takes several megabytes, so only the one in view and its neighbours are kept at the
                    // story's size, the rest at half; on the last page all are kept at the size they're shown.
                    readonly property real textureScale: root.stage === "end" ? root.cardScale
                                                       : Math.abs(index - root.current) <= 1 ? root.storyScale : root.storyScale / 2
                    layer.textureSize: Qt.size(Math.max(64, Math.ceil(1080 * textureScale * Screen.devicePixelRatio)),
                                               Math.max(64, Math.ceil(1920 * textureScale * Screen.devicePixelRatio)))
                    layer.effect: MultiEffect {
                        maskEnabled: true
                        maskSource: cornerMask
                        maskThresholdMin: 0.5
                        maskSpreadAtMin: 1.0
                    }
                }
            }

            MouseArea {
                anchors.fill: parent
                enabled: root.stage !== "intro" && root.revealed
                // Takes the hover too, so nothing under the cards shows its tooltip through them.
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                pressAndHoldInterval: 250
                onPressAndHold: if (root.stage === "story") root.holding = true
                onReleased: root.holding = false
                onCanceled: root.holding = false
                onClicked: mouse => {
                    if (root.stage === "story") {
                        root.step(mouse.x < width / 3 ? -1 : 1)
                    } else {
                        const width = 1080 * root.cardScale + 24
                        root.step(Math.round((mouse.x - root.cardCentre.x) / width))
                    }
                }
            }
        }

        // The story's controls: a segment a card, the title, mute and close.
        ColumnLayout {
            visible: root.stage === "story"
            x: 24
            y: 16
            width: parent.width - 48
            spacing: 8

            Row {
                id: segments
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: root.shownCards.length

                    Rectangle {
                        required property int index
                        width: (segments.width - segments.spacing * (root.shownCards.length - 1)) / root.shownCards.length
                        height: 3
                        radius: 2
                        color: Qt.alpha("white", 0.3)

                        Rectangle {
                            height: parent.height
                            radius: 2
                            width: parent.width * (index < root.current ? 1 : index === root.current ? root.progress : 0)
                            color: "white"
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: root.title
                    color: "white"
                    font.family: displayFont
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }

                Label {
                    visible: root.paused
                    text: qsTr("Paused")
                    color: Qt.alpha("white", 0.8)
                    font.family: "Silkscreen"
                    font.pixelSize: 12
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: root.muted ? "volume-x" : "volume-2"
                    tint: "white"
                    tooltipText: root.muted ? qsTr("Play the song") : qsTr("Mute the song")
                    onClicked: root.muted = !root.muted
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: "x"
                    tint: "white"
                    tooltipText: qsTr("Close")
                    onClicked: root.close()
                }
            }
        }

        // The title page's own mute and close.
        Row {
            visible: root.stage === "intro"
            anchors.right: parent.right
            anchors.rightMargin: 24
            y: 16
            spacing: 8

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: root.muted ? "volume-x" : "volume-2"
                tint: "white"
                tooltipText: root.muted ? qsTr("Play the song") : qsTr("Mute the song")
                onClicked: root.muted = !root.muted
            }

            PressDepthIconButton {
                boxSize: 34
                iconSize: 16
                iconName: "x"
                tint: "white"
                tooltipText: qsTr("Close")
                onClicked: root.close()
            }
        }

        // The last page: pick a card, then copy or save it.
        ColumnLayout {
            visible: root.stage === "end"
            anchors.fill: parent
            anchors.topMargin: 16
            anchors.bottomMargin: 24
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: root.show ? qsTr("Cassette Rewind") : ""
                    color: Qt.alpha("white", 0.8)
                    font.family: "Silkscreen"
                    font.pixelSize: 14
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: root.muted ? "volume-x" : "volume-2"
                    tint: "white"
                    tooltipText: root.muted ? qsTr("Play the song") : qsTr("Mute the song")
                    onClicked: root.muted = !root.muted
                }

                PressDepthIconButton {
                    boxSize: 34
                    iconSize: 16
                    iconName: "x"
                    tint: "white"
                    tooltipText: qsTr("Close")
                    onClicked: root.close()
                }
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: root.shownCards.length > 1 ? qsTr("Pick a card to share") : root.title
                color: "white"
                font.family: "Space Grotesk"
                font.weight: Font.Light
                font.pixelSize: 34
            }

            Item {
                id: endSlot
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: 4
                Layout.bottomMargin: 4
            }

            // A dot in each card's own colour; the picked one longer.
            Row {
                visible: root.shownCards.length > 1
                Layout.alignment: Qt.AlignHCenter
                spacing: 6

                Repeater {
                    model: root.shownCards

                    Rectangle {
                        required property var modelData
                        required property int index
                        readonly property bool picked: index === root.picked
                        anchors.verticalCenter: parent.verticalCenter
                        width: picked ? 24 : 8
                        height: 8
                        radius: 4
                        color: Qt.alpha(root.panelOf(modelData), picked ? 1 : 0.7)
                        border.width: 1
                        border.color: Qt.alpha("white", picked ? 0.9 : 0.3)

                        Behavior on width { NumberAnimation { duration: 200 } }
                    }
                }
            }

            Row {
                visible: root.minuteCards.length > 0
                Layout.alignment: Qt.AlignHCenter
                spacing: 8

                FilterChip {
                    text: qsTr("Plays")
                    selected: !root.byMinutes
                    onClicked: root.byMinutes = false
                }

                FilterChip {
                    text: qsTr("Minutes")
                    selected: root.byMinutes
                    onClicked: root.byMinutes = true
                }
            }

            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: 10
                // Ready once the card is shown, and one image at a time.
                enabled: root.revealed && !root.exporting
                opacity: enabled ? 1 : 0.4

                SettingButton {
                    text: qsTr("Copy image")
                    iconName: "copy"
                    onClicked: root.copyCard(root.shownCards[root.picked])
                }

                SettingButton {
                    text: qsTr("Save image")
                    iconName: "image"
                    primary: true
                    onClicked: {
                        const card = root.shownCards[root.picked]
                        saveDialog.card = card
                        const name = root.shownCards.length > 1 ? card.label + " " + (root.picked + 1) : card.label
                        saveDialog.selectedFile = saveDialog.currentFolder + "/" + name.replace(/[\\/:*?"<>|]/g, "-") + ".png"
                        saveDialog.open()
                    }
                }
            }

            Label {
                visible: root.exportStatus !== ""
                Layout.alignment: Qt.AlignHCenter
                text: root.exportStatus
                color: "white"
                font.family: bodyFont
                font.pixelSize: 13
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }

            SettingButton {
                visible: root.show
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Watch again")
                iconName: "rotate-ccw"
                onClicked: {
                    root.current = 0
                    root.start()
                }
            }
        }

        // The image that goes out, drawn just outside the window while it's made: the picked card at full size, a
        // little smaller over its own ground.
        Item {
            id: frame
            visible: root.exporting
            x: content.width + 100
            width: 1080
            height: 1920

            Ground {
                anchors.fill: parent
                panel: exportedFace.panel
                art: exportedFace.lead
                counter: exportedFace
                grooves: cardGrooves
            }

            Rectangle {
                anchors.fill: parent
                color: Qt.alpha("black", 0.35)
            }

            RectangularShadow {
                anchors.centerIn: parent
                width: 1080 * 0.82
                height: 1920 * 0.82
                radius: 44
                blur: 48
                offset.y: 16
                color: "#80000000"
            }

            RecordCard {
                id: exportedFace
                anchors.centerIn: parent
                scale: 0.82
                counted: false
                card: root.exportedCard
                onLoadingChanged: if (loading === 0) root.grabFrame()
                layer.enabled: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: cornerMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save image")
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.PicturesLocation)
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG image (*.png)")]
        property var card: ({})
        onAccepted: root.saveCard(card, selectedFile)
    }
}
