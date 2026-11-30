pragma Singleton
import QtQuick

QtObject {
    readonly property int durationFast: 120
    readonly property int durationStd: 200
    readonly property int durationEmphasis: 240
    readonly property int durationOverlay: 280

    readonly property int easingStd: Easing.OutCubic
    readonly property int easingBounce: Easing.OutBack

    readonly property real flickDeceleration: 900
    readonly property real maximumFlickVelocity: 4500
    readonly property int cacheBuffer: 350
}
