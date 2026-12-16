import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "LibraryTidy.js" as LibraryTidy

Popup {
    id: root

    property var track: ({})
    // Set when editing several songs: only shared fields are shown and only edited ones are saved.
    property var tracks: []
    readonly property bool batch: tracks.length > 1
    property var edited: ({})
    // The fields as a song was opened, so only changes are written to its file.
    property var original: ({})
    required property var appWindow
    property string errorText: ""
    property string noteText: ""
    property bool lookingUp: false
    property bool saving: false

    parent: Overlay.overlay
    modal: true
    focus: true
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Math.min(parent.width - 64, 640)
    height: Math.min(parent.height - 64, 720)
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function shared(field) {
        const first = tracks[0][field]
        return tracks.every(item => String(item[field] || "") === String(first || "")) ? (first || "") : ""
    }

    function openForMany(list) {
        tracks = list || []
        if (tracks.length === 0) return
        if (tracks.length === 1) return openFor(tracks[0])
        track = ({})
        edited = ({})
        errorText = ""
        noteText = ""
        lookingUp = false
        artistInput.text = shared("artist")
        albumInput.text = shared("album")
        genreInput.text = shared("genre")
        labelInput.text = shared("label")
        yearInput.text = shared("year") || ""
        discInput.text = shared("discNumber") || ""
        commentInput.text = shared("comment")
        open()
    }

    function markEdited(field) {
        edited = Object.assign({}, edited, { [field]: true })
    }

    function placeholderFor(field, label) {
        return batch && shared(field) === "" ? qsTr("Mixed") : label
    }

    function openFor(value) {
        tracks = []
        track = value || ({})
        errorText = ""
        noteText = ""
        lookingUp = false
        titleInput.text = track.title || ""
        artistInput.text = track.artist || ""
        albumInput.text = track.album || ""
        genreInput.text = track.genre || ""
        labelInput.text = track.label || ""
        yearInput.text = track.year || ""
        trackInput.text = track.trackNumber || ""
        discInput.text = track.discNumber || ""
        commentInput.text = track.comment || ""
        lyricsInput.text = track.lyrics || ""
        original = currentValues()
        open()
    }

    function currentValues() {
        return { title: titleInput.text, artist: artistInput.text, album: albumInput.text, genre: genreInput.text,
                 label: labelInput.text, year: yearInput.text, trackNumber: trackInput.text,
                 discNumber: discInput.text, comment: commentInput.text, lyrics: lyricsInput.text }
    }

    Connections {
        target: services
        function onMusicBrainzTagsReady(filePath, tags, problem) {
            if (!root.lookingUp || filePath !== root.track.filePath) return
            root.lookingUp = false
            if (problem) {
                root.noteText = problem === "off" ? qsTr("MusicBrainz is turned off. Turn it on in Settings, under Network & Services.")
                                                  : qsTr("MusicBrainz is busy right now. Try again in a minute.")
                return
            }
            const inputs = { title: titleInput, artist: artistInput, album: albumInput, year: yearInput,
                             trackNumber: trackInput, discNumber: discInput }
            const current = {}
            Object.keys(inputs).forEach(field => current[field] = inputs[field].text)
            const changed = LibraryTidy.tagChanges(current, tags)
            changed.forEach(change => inputs[change.field].text = change.to)
            root.noteText = Object.keys(tags).length === 0 ? qsTr("MusicBrainz has no confident match for this song.")
                          : changed.length === 0 ? qsTr("MusicBrainz agrees with these tags.")
                          : qsTr("MusicBrainz changed: %1. Check them, then Save.").arg(changed.map(change => change.label).join(", "))
        }
    }

    background: Rectangle {
        radius: 14
        color: surfaceCard
        border.width: 1
        border.color: borderSubtle
    }

    contentItem: ColumnLayout {
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 18
            Layout.topMargin: 18
            Layout.bottomMargin: 14

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: root.batch ? qsTr("Edit %n song(s)", "", root.tracks.length) : qsTr("Edit metadata"); color: textPrimary; font.family: displayFont; font.pixelSize: 20; font.weight: Font.Bold }
                Label {
                    Layout.fillWidth: true
                    text: root.batch ? qsTr("Only the fields you change are saved") : (root.track.fileName || "")
                    color: textSecondary
                    font.family: bodyFont
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
            }

            TransportButton { buttonSize: 32; iconName: "x"; tooltipText: qsTr("Close"); onClicked: root.close() }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: borderSubtle }

        AppFlickable {
            id: metadataScroll
            readonly property real availableWidth: width
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 18
            clip: true
            contentWidth: availableWidth
            contentHeight: metadataGrid.implicitHeight + 24
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: AutoHideScrollBar {}

            GridLayout {
                id: metadataGrid
                width: metadataScroll.availableWidth
                columns: 2
                columnSpacing: 14
                rowSpacing: 12

                Label { visible: !root.batch; text: qsTr("Title"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12; Layout.preferredWidth: 110 }
                RefineTextInput { id: titleInput; visible: !root.batch; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: qsTr("Title") }
                Label { text: qsTr("Artist"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: artistInput; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: root.placeholderFor("artist", qsTr("Artist")); onEdited: root.markEdited("artist") }
                Label { text: qsTr("Album"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: albumInput; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: root.placeholderFor("album", qsTr("Album")); onEdited: root.markEdited("album") }
                Label { text: qsTr("Genre"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: genreInput; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: root.placeholderFor("genre", qsTr("Genre")); onEdited: root.markEdited("genre") }
                Label { text: qsTr("Label"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: labelInput; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: root.placeholderFor("label", qsTr("Label")); onEdited: root.markEdited("label") }
                Label { text: qsTr("Year"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: yearInput; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: root.placeholderFor("year", qsTr("Year")); onEdited: root.markEdited("year") }
                Label { visible: !root.batch; text: qsTr("Track number"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: trackInput; visible: !root.batch; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: qsTr("Track number") }
                Label { text: qsTr("Disc number"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                RefineTextInput { id: discInput; Layout.fillWidth: true; Layout.minimumWidth: 0; placeholder: root.placeholderFor("discNumber", qsTr("Disc number")); onEdited: root.markEdited("discNumber") }
                Label { text: qsTr("Comment"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12; Layout.columnSpan: 2 }
                TextArea {
                    id: commentInput
                    onTextChanged: if (activeFocus) root.markEdited("comment")
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Layout.preferredHeight: 78
                    wrapMode: TextArea.Wrap
                    color: textPrimary
                    font.family: bodyFont
                    font.pixelSize: 13
                    selectByMouse: true
                    background: Rectangle { radius: 10; color: surfaceInput; border.width: 1; border.color: commentInput.activeFocus ? recordRed : borderSubtle }
                }
                RowLayout {
                    visible: !root.batch
                    Layout.columnSpan: 2
                    Layout.fillWidth: true

                    Label { text: qsTr("Lyrics"); color: textSecondary; font.family: bodyFont; font.pixelSize: 12 }
                    Item { Layout.fillWidth: true }
                    SettingButton {
                        text: qsTr("Find with LRCLIB")
                        iconName: "search"
                        onClicked: root.appWindow.openLyricsSearch(function(lyrics) { lyricsInput.text = lyrics })
                    }
                }
                TextArea {
                    id: lyricsInput
                    visible: !root.batch
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Layout.preferredHeight: 112
                    wrapMode: TextArea.Wrap
                    color: textPrimary
                    font.family: bodyFont
                    font.pixelSize: 13
                    selectByMouse: true
                    background: Rectangle { radius: 10; color: surfaceInput; border.width: 1; border.color: lyricsInput.activeFocus ? recordRed : borderSubtle }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 8
            visible: text.length > 0
            text: root.errorText || root.noteText
            color: root.errorText ? accentText : textSecondary
            font.family: bodyFont
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            SettingButton {
                visible: !root.batch
                text: qsTr("Change cover art")
                iconName: "disc"
                onClicked: root.appWindow.openCoverSearch(albumInput.text, artistInput.text, root.track.filePath)
            }
            SettingButton {
                visible: !root.batch
                enabled: !root.lookingUp
                text: root.lookingUp ? qsTr("Looking up...") : qsTr("Fill from MusicBrainz")
                iconName: "search"
                onClicked: {
                    root.lookingUp = true
                    root.noteText = ""
                    // The fields as they are now, so a corrected title or artist finds the right song.
                    services.findMusicBrainzTags({ filePath: root.track.filePath, title: titleInput.text,
                                                   artist: artistInput.text, album: albumInput.text,
                                                   durationSeconds: root.track.durationSeconds })
                }
            }
            Item { Layout.fillWidth: true }
            SettingButton { text: qsTr("Cancel"); onClicked: root.close() }
            SettingButton {
                text: qsTr("Save")
                primary: true
                enabled: !root.saving
                onClicked: {
                    const values = root.currentValues()
                    const changes = {}
                    if ([yearInput, trackInput, discInput].some(input => input.visible && !/^\d*$/.test(input.text.trim()))) {
                        root.errorText = qsTr("Year, track and disc must be whole numbers.")
                        return
                    }
                    if (root.batch) {
                        Object.keys(root.edited).forEach(field => changes[field] = values[field])
                        if (Object.keys(changes).length === 0) return root.close()
                        const paths = root.tracks.map(item => item.filePath)
                        const editing = root.tracks
                        root.saving = true
                        library.updateTracksMetadata(paths, changes, failed => {
                            root.saving = false
                            const playing = library.tracksForPaths([player.currentTrack.filePath])[0]
                            if (playing)
                                player.updateCurrentTrackMetadata(playing)
                            // Closed, and maybe opened for other songs, while these were being saved.
                            if (!root.visible || root.tracks !== editing) return
                            if (failed.length === 0) {
                                root.appWindow.clearTrackSelection()
                                root.close()
                            } else {
                                root.errorText = qsTr("%1 of %n file(s) could not be saved.", "", paths.length).arg(failed.length)
                            }
                        })
                        return
                    }
                    Object.keys(values).filter(field => values[field] !== root.original[field])
                        .forEach(field => changes[field] = values[field])
                    if (Object.keys(changes).length === 0) return root.close()
                    const updated = library.updateTrackMetadata(Object.assign({ filePath: root.track.filePath }, changes))
                    if (updated.filePath) {
                        player.updateCurrentTrackMetadata(updated)
                        root.close()
                    } else {
                        root.errorText = qsTr("Could not save metadata for this file.")
                    }
                }
            }
        }
    }
}
