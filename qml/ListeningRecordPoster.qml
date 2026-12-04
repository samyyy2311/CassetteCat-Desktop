import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "Milestones.js" as Milestones

// A poster of one list from the record, a whole year, or a single milestone drawn as an award record, saved as an
// image to share.
AppDialog {
    id: root
    required property var appWindow
    property string headerTitle: ""
    // A list: its title and period, and rows of {label, title, detail, track or artist}.
    property string listTitle: ""
    property string period: ""
    property var items: []
    property bool roundPictures: false
    // Or a milestone, {kind, threshold, at, artist}.
    property var milestone: null
    // Or a year, {year, minutes, plays, artists, songs, albums}, with the first five of each list.
    property var yearCard: null

    readonly property var tier: milestone ? Milestones.tier(milestone.threshold) : null
    // The preview shrinks to fit a short window; the saved image is always full size.
    readonly property real previewScale: Math.min(1, Math.max(0.5, ((parent ? parent.height : 900) - 230) / 450))
    // Pictures still loading, which the saved image waits for, and where it goes once they're in.
    property int picturesLoading: 0
    property string pendingPath: ""

    function savePoster(path) {
        pendingPath = path
        if (picturesLoading > 0) return
        pendingPath = ""
        poster.grabToImage(result => {
            const saved = result.saveToFile(path)
            root.appWindow.playlistStatus = saved ? qsTr("Poster saved") : qsTr("Couldn't save the poster")
            if (saved) root.close()
        })
    }

    onPicturesLoadingChanged: if (picturesLoading === 0 && pendingPath) savePoster(pendingPath)
    onClosed: pendingPath = ""

    function showList(header, title, periodText, rows, round) {
        milestone = null
        yearCard = null
        headerTitle = header
        listTitle = title
        period = periodText
        items = rows
        roundPictures = round
        open()
    }

    function showMilestone(header, reached) {
        items = []
        yearCard = null
        headerTitle = header
        milestone = reached
        open()
    }

    function showYear(card) {
        if (!card) return
        items = []
        milestone = null
        headerTitle = qsTr("Rewind")
        listTitle = "" + card.year
        yearCard = card
        open()
    }

    maxWidth: 452

    contentItem: ColumnLayout {
        spacing: 16

        DialogHeader {
            iconName: "share-2"
            title: root.milestone ? qsTr("Share Milestone")
                 : root.yearCard ? qsTr("Share %1").arg(root.yearCard.year)
                 : qsTr("Share %1").arg(root.listTitle)
            subtitle: qsTr("Saved as an image you can post or send")
        }

        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 360 * root.previewScale
            Layout.preferredHeight: 450 * root.previewScale
            clip: true

            Rectangle {
                id: poster
                width: 1080
                height: 1350
                scale: 360 * root.previewScale / 1080
                transformOrigin: Item.TopLeft
                color: "#0B0A0D"

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 30
                    radius: 28
                    color: "transparent"
                    border.width: 3
                    border.color: "#2E2A27"
                }

                Label {
                    x: 55
                    y: 62
                    text: root.headerTitle
                    color: "#FFFFFF"
                    font.family: displayFont
                    font.pixelSize: 36
                    font.weight: Font.Bold
                }

                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 55
                    y: 66
                    spacing: 12

                    LucideIcon {
                        width: 32
                        height: 32
                        icon: "logo"
                        color: "#FFFFFF"
                    }

                    Label {
                        text: "CassetteCat"
                        color: "#FFFFFF"
                        font.family: displayFont
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                    }
                }

                Item {
                    id: listPoster
                    anchors.fill: parent
                    visible: !root.milestone && !root.yearCard
                    readonly property real listTop: 280
                    readonly property real listHeight: height - listTop - 70
                    readonly property real rowHeight: Math.min(200, listHeight / Math.max(1, root.items.length))
                    readonly property real art: rowHeight - 18

                    Label {
                        x: 55
                        y: 140
                        width: parent.width - 110
                        text: root.listTitle
                        color: "#FFFFFF"
                        font.family: displayFont
                        font.pixelSize: 56
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                    }

                    Label {
                        x: 55
                        y: 210
                        text: root.period
                        color: "#BEFFFFFF"
                        font.family: monoFont
                        font.pixelSize: 28
                    }

                    Repeater {
                        model: root.items

                        Item {
                            id: posterRow
                            required property var modelData
                            required property int index
                            x: 55
                            y: listPoster.listTop + (listPoster.listHeight - listPoster.rowHeight * root.items.length) / 2
                               + index * listPoster.rowHeight
                            width: listPoster.width - 110
                            height: listPoster.art

                            Label {
                                id: rank
                                anchors.verticalCenter: parent.verticalCenter
                                width: listPoster.rowHeight * 0.62
                                text: posterRow.modelData.label
                                color: recordRed
                                font.family: monoFont
                                font.pixelSize: listPoster.rowHeight * 0.3
                            }

                            Column {
                                anchors.left: rank.right
                                anchors.right: picture.left
                                anchors.rightMargin: 20
                                anchors.verticalCenter: parent.verticalCenter

                                Label {
                                    width: parent.width
                                    text: posterRow.modelData.title
                                    color: "#FFFFFF"
                                    font.family: displayFont
                                    font.pixelSize: listPoster.rowHeight * 0.3
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Label {
                                    width: parent.width
                                    visible: text !== ""
                                    text: posterRow.modelData.detail || ""
                                    color: "#AAFFFFFF"
                                    font.family: bodyFont
                                    font.pixelSize: listPoster.rowHeight * 0.22
                                    elide: Text.ElideRight
                                }
                            }

                            Item {
                                id: picture
                                anchors.right: parent.right
                                width: listPoster.art
                                height: listPoster.art

                                Cover {
                                    anchors.fill: parent
                                    visible: !root.roundPictures
                                    track: posterRow.modelData.track || ({})
                                    radius: 12
                                    onLoadingArtworkChanged: root.picturesLoading += loadingArtwork ? 1 : -1
                                    Component.onCompleted: if (loadingArtwork) root.picturesLoading++
                                    Component.onDestruction: if (loadingArtwork) root.picturesLoading--
                                }

                                ArtistPhoto {
                                    anchors.fill: parent
                                    visible: root.roundPictures
                                    artist: root.roundPictures ? posterRow.modelData.title : ""
                                    onLoadingChanged: root.picturesLoading += loading ? 1 : -1
                                    Component.onCompleted: if (loading) root.picturesLoading++
                                    Component.onDestruction: if (loading) root.picturesLoading--
                                }
                            }
                        }
                    }
                }

                Item {
                    anchors.fill: parent
                    visible: root.yearCard !== null

                    Label {
                        x: 55
                        y: 140
                        text: root.yearCard ? root.yearCard.year : ""
                        color: "#FFFFFF"
                        font.family: displayFont
                        font.pixelSize: 56
                        font.weight: Font.Bold
                    }

                    Label {
                        x: 55
                        y: 230
                        text: root.yearCard ? Number(root.yearCard.minutes).toLocaleString(Qt.locale(), "f", 0) : ""
                        color: "#FFFFFF"
                        font.family: displayFont
                        font.pixelSize: 150
                        font.weight: Font.Bold
                    }

                    Label {
                        x: 60
                        y: 420
                        text: root.yearCard
                            ? qsTr("minutes listened") + "  ·  " + qsTr("%n play(s)", "", root.yearCard.plays)
                            : ""
                        color: "#D2FFFFFF"
                        font.family: bodyFont
                        font.pixelSize: 30
                    }

                    // Stacked rather than placed, so each list starts below the last however tall it is.
                    Column {
                        x: 55
                        y: 500
                        width: parent.width - 110
                        spacing: 30

                        Repeater {
                            model: root.yearCard ? [
                                { title: qsTr("Top Artists"), names: root.yearCard.artists },
                                { title: qsTr("Top Songs"), names: root.yearCard.songs },
                                { title: qsTr("Top Albums"), names: root.yearCard.albums }
                            ] : []

                            Column {
                                id: yearList
                                required property var modelData
                                width: parent.width
                                spacing: 4

                                Label {
                                    bottomPadding: 6
                                    text: yearList.modelData.title
                                    color: recordRed
                                    font.family: monoFont
                                    font.pixelSize: 24
                                    font.capitalization: Font.AllUppercase
                                    font.letterSpacing: 2
                                }

                                Repeater {
                                    model: yearList.modelData.names

                                    Label {
                                        required property var modelData
                                        required property int index
                                        width: parent.width
                                        text: (index + 1) + "   " + modelData
                                        color: "#FFFFFF"
                                        font.family: displayFont
                                        font.pixelSize: 28
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                        maximumLineCount: 1
                                    }
                                }
                            }
                        }
                    }
                }

                Item {
                    anchors.fill: parent
                    visible: root.milestone !== null

                    MilestoneRecord {
                        id: award
                        x: (parent.width - width) / 2
                        y: 215
                        width: 700
                        height: 700
                        threshold: root.milestone ? root.milestone.threshold : 100
                        artist: root.milestone ? root.milestone.artist || "" : ""
                        onLoadingChanged: root.picturesLoading += loading ? 1 : -1
                        Component.onCompleted: if (loading) root.picturesLoading++
                    }

                    Label {
                        visible: root.milestone !== null && !root.milestone.artist
                        anchors.horizontalCenter: award.horizontalCenter
                        y: award.y + award.height / 2 - 100
                        text: root.tier ? Milestones.tierName(root.tier.name).toUpperCase() : ""
                        color: "#AA000000"
                        font.family: monoFont
                        font.pixelSize: 26
                        font.letterSpacing: 2
                    }

                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 975
                        width: parent.width - 120
                        spacing: 6

                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: !root.milestone ? "" : root.milestone.artist
                                ? root.milestone.artist
                                : root.milestone.kind === "minutes" ? qsTr("Listening time") : qsTr("Songs played")
                            color: "#FFFFFF"
                            font.family: displayFont
                            font.pixelSize: 44
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                        }

                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: root.milestone ? Number(root.milestone.threshold).toLocaleString(Qt.locale(), "f", 0) : ""
                            color: "#FFFFFF"
                            font.family: displayFont
                            font.pixelSize: 100
                            font.weight: Font.Bold
                        }

                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: root.milestone && root.milestone.kind === "minutes" ? qsTr("minutes listened")
                                : root.milestone && root.milestone.artist ? qsTr("plays") : qsTr("songs played through")
                            color: "#D2FFFFFF"
                            font.family: bodyFont
                            font.pixelSize: 30
                        }

                        Label {
                            width: parent.width
                            topPadding: 18
                            horizontalAlignment: Text.AlignHCenter
                            text: root.milestone
                                ? Milestones.tierName(root.tier.name).toUpperCase() + "  ·  "
                                  + new Date(root.milestone.at).toLocaleDateString(Qt.locale(), "d MMM yyyy")
                                : ""
                            color: root.tier ? root.tier.color : "#FFFFFF"
                            font.family: monoFont
                            font.pixelSize: 24
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            Item { Layout.fillWidth: true }

            SettingButton {
                text: qsTr("Cancel")
                onClicked: root.close()
            }

            SettingButton {
                text: qsTr("Save image")
                iconName: "image"
                primary: true
                onClicked: saveDialog.open()
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save poster")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "png"
        nameFilters: [qsTr("PNG image (*.png)")]
        onAccepted: root.savePoster(library.localPath(selectedFile))
    }
}
