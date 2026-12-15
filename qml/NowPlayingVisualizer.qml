import QtQuick

Canvas {
    id: root

    // "meter", "dots" or "lines"; matches the Android player's three styles.
    property string style: "meter"
    property var levels: []
    property bool playing: false
    property color accent: recordRed
    property color peakColor: textPrimary

    property var shown: []
    property var peaks: []
    property real time: 0

    function step(dt) {
        const ease = 1 - Math.exp(-dt / 0.07)
        const next = [], nextPeaks = []
        for (let i = 0; i < Math.max(levels.length, shown.length); ++i) {
            const target = playing ? (levels[i] || 0) : 0
            const level = (shown[i] || 0) + (target - (shown[i] || 0)) * ease
            next.push(level)
            nextPeaks.push(playing ? Math.max(level, (peaks[i] || 0) - dt / 1.6) : level)
        }
        // Once paused, the shape settles to nothing and the area is left empty.
        const settled = !playing && next.every(level => level < 0.01)
        shown = settled ? [] : next
        peaks = settled ? [] : nextPeaks
        time += dt
        requestPaint()
    }

    function drawMeter(ctx) {
        const columns = shown.length, rows = 8, gap = 3
        const cellW = (width - gap * (columns - 1)) / columns
        const cellH = (height - gap * (rows - 1)) / rows
        for (let c = 0; c < columns; ++c) {
            const x = c * (cellW + gap)
            const lit = shown[c] * rows
            for (let r = 0; r < lit; ++r) {
                const y = height - (r + 1) * cellH - r * gap
                ctx.fillStyle = Qt.alpha(accent, Math.min(1, lit - r))
                ctx.beginPath()
                ctx.roundedRect(x, y, cellW, cellH, 1.5, 1.5)
                ctx.fill()
            }
            const peakRow = Math.min(rows - 1, Math.floor(peaks[c] * rows))
            if (peaks[c] > 0.05) {
                ctx.fillStyle = Qt.alpha(peakColor, 0.7)
                ctx.fillRect(x, height - (peakRow + 1) * cellH - peakRow * gap, cellW, cellH * 0.25)
            }
        }
    }

    function drawDots(ctx) {
        const columns = shown.length, half = height / 2
        const colStep = width / columns, rowStep = half / 4.5
        const radius = 0.32 * Math.min(colStep, rowStep)
        for (let c = 0; c < columns; ++c) {
            const x = (c + 0.5) * colStep
            ctx.fillStyle = Qt.alpha(accent, 0.25)
            ctx.beginPath()
            ctx.arc(x, half, radius * 0.8, 0, 2 * Math.PI)
            ctx.fill()
            const fill = shown[c] * 4
            for (let r = 1; r <= 4 && r - 1 < fill; ++r) {
                const alpha = Math.min(1, fill - (r - 1)) * Math.max(0, 1 - 0.12 * (r - 1))
                ctx.fillStyle = Qt.alpha(accent, alpha)
                for (const y of [half - r * rowStep, half + r * rowStep]) {
                    ctx.beginPath()
                    ctx.arc(x, y, radius, 0, 2 * Math.PI)
                    ctx.fill()
                }
            }
        }
    }

    function drawLines(ctx) {
        const groups = [[0, 7], [8, 19], [20, 31]]
        const strokes = [[2, 1], [1.5, 0.72], [1.5, 0.44]]
        const half = height / 2, points = Math.max(2, Math.round(width / 3))
        for (let i = 0; i < 3; ++i) {
            const first = groups[i][0], last = Math.min(groups[i][1], shown.length - 1)
            if (last <= first)
                continue
            ctx.strokeStyle = Qt.alpha(accent, strokes[i][1])
            ctx.lineWidth = strokes[i][0]
            ctx.beginPath()
            for (let p = 0; p <= points; ++p) {
                const u = p / points
                const band = first + u * (last - first)
                const lower = Math.floor(band), upper = Math.min(last, lower + 1)
                const level = (shown[lower] || 0) + ((shown[upper] || 0) - (shown[lower] || 0)) * (band - lower)
                const wave = Math.sin(u * (4 + 3 * i) * Math.PI + time * (2.4 + 0.9 * i) + i)
                const y = half - level * Math.sin(Math.PI * u) * wave * half * 0.9
                if (p === 0)
                    ctx.moveTo(0, y)
                else
                    ctx.lineTo(u * width, y)
            }
            ctx.stroke()
        }
    }

    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        if (shown.length === 0)
            return
        if (style === "dots")
            drawDots(ctx)
        else if (style === "lines")
            drawLines(ctx)
        else
            drawMeter(ctx)
    }

    onStyleChanged: requestPaint()

    FrameAnimation {
        running: root.visible && (root.playing || root.shown.length > 0)
        onTriggered: root.step(frameTime)
    }
}
