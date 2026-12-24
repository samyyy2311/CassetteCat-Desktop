import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

BottomSheet {
    id: root
    property string activeTab: "songs"
    property string currentFilter: "ALL"
    property bool serverSongs: false
    property string currentSongSort: "title"
    property string currentArtistSort: "name"
    property string currentAlbumSort: "album"
    property string currentGenreSort: "count"
    property string currentFolderSort: "name"
    property string currentRadioSort: "votes"
    property bool currentSortAscending: true
    property string radioCountry: ""
    property string radioLanguage: ""
    property string radioTag: "ALL"

    signal filterSelected(string filterId)
    signal sortSelected(string sortId)
    signal sortDirectionToggled()
    signal resetRequested()
    signal radioCountrySelected(string country)
    signal radioLanguageSelected(string language)
    signal radioTagSelected(string tag)
    signal radioFiltersSubmitted()

    property bool isCustomized: {
        if (activeTab === "radio") return radioCountry.length > 0 || radioLanguage.length > 0 || radioTag !== "ALL" || currentRadioSort !== "votes" || currentSortAscending
        if (currentFilter !== "ALL") return true
        if (activeTab === "songs" && (!currentSortAscending || currentSongSort !== "title")) return true
        if (activeTab === "artists" && (!currentSortAscending || currentArtistSort !== "name")) return true
        if (activeTab === "albums" && (!currentSortAscending || currentAlbumSort !== "album")) return true
        if (activeTab === "genres" && (currentSortAscending || currentGenreSort !== "count")) return true
        if (activeTab === "folders" && (!currentSortAscending || currentFolderSort !== "name")) return true
        return false
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 14

        Label {
            text: qsTr("Refine & Sort")
            color: textPrimary
            font.family: displayFont
            font.pixelSize: 18
            font.weight: Font.Bold
        }

        Item { Layout.fillWidth: true }

        Rectangle {
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredHeight: 32
            Layout.preferredWidth: rstContentRow.implicitWidth + 28
            radius: 16
            color: rstMouse.containsMouse ? Qt.alpha(recordRed, 0.12) : "transparent"
            border.width: 1.2
            border.color: root.isCustomized ? recordRed : Qt.alpha(recordRed, 0.25)

            Behavior on border.color { ColorAnimation { duration: 120 } }
            Behavior on color { ColorAnimation { duration: 120 } }

            RowLayout {
                id: rstContentRow
                anchors.centerIn: parent
                spacing: 8

                LucideIcon {
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    icon: "rotate-ccw"
                    color: recordRedHover
                }

                Label {
                    text: qsTr("Reset")
                    color: accentText
                    font.family: displayFont
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
            }

            PressArea {
                id: rstMouse
                anchors.fill: parent
                name: qsTr("Reset")
                onClicked: root.resetRequested()
            }
        }

        TransportButton {
            Layout.alignment: Qt.AlignVCenter
            Accessible.name: qsTr("Close")
            buttonSize: 32
            iconName: "x"
            tooltipText: qsTr("Close")
            onClicked: root.close()
        }
    }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: root.activeTab === "songs" ? implicitHeight : 0
                visible: root.activeTab === "songs"
                spacing: 8

                Label {
                    text: qsTr("FILTER BY")
                    color: silverDim
                    font.family: monoFont
                    font.pixelSize: 10
                    font.weight: Font.Bold
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        model: [
                            { id: "ALL", label: qsTr("All songs"), icon: "music" },
                            { id: "FAVORITES", label: qsTr("Favorites"), icon: "heart" },
                            ...(root.serverSongs ? [{ id: "DOWNLOADED", label: qsTr("Downloaded"), icon: "download" }] : []),
                            { id: "RECENTLY_ADDED", label: qsTr("Recently added"), icon: "clock" },
                            { id: "FLAC", label: qsTr("FLAC / Lossless"), icon: "audio-lines" },
                            { id: "MP3", label: "MP3", icon: "music" },
                            { id: "AAC", label: qsTr("AAC / M4A"), icon: "music" }
                        ]

                        Rectangle {
                            property bool isSelected: root.currentFilter === modelData.id
                            width: fRow.implicitWidth + 24
                            height: 36
                            radius: 18
                            color: "transparent"
                            border.width: isSelected ? 1.5 : 1
                            border.color: isSelected ? recordRed : (fMouse.containsMouse ? Qt.alpha(textStrong, 0.27) : root.appWindow.borderSubtle)

                            Behavior on border.color { ColorAnimation { duration: 120 } }

                            RowLayout {
                                id: fRow
                                anchors.centerIn: parent
                                spacing: 8

                                LucideIcon {
                                    Layout.preferredWidth: 14
                                    Layout.preferredHeight: 14
                                    icon: modelData.icon
                                    color: parent.parent.isSelected ? recordRedHover : (fMouse.containsMouse ? textPrimary : textSecondary)
                                }

                                Label {
                                    text: modelData.label
                                    color: parent.parent.isSelected ? recordRedHover : (fMouse.containsMouse ? textPrimary : textSecondary)
                                    font.family: displayFont
                                    font.pixelSize: 13
                                    font.weight: parent.parent.isSelected ? Font.DemiBold : Font.Normal
                                }
                            }

                            PressArea {
                                id: fMouse
                                anchors.fill: parent
                                name: modelData.label
                                Accessible.role: Accessible.RadioButton
                                Accessible.checkable: true
                                Accessible.checked: parent.isSelected
                                onClicked: root.filterSelected(modelData.id)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: root.activeTab === "radio" ? implicitHeight : 0
                visible: root.activeTab === "radio"
                spacing: 8

                Label {
                    text: qsTr("FILTER BY")
                    color: silverDim
                    font.family: monoFont
                    font.pixelSize: 10
                    font.weight: Font.Bold
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    RefineTextInput {
                        Layout.fillWidth: true
                        placeholder: qsTr("Country (e.g. India)")
                        text: root.radioCountry
                        onEdited: function(country) { root.radioCountrySelected(country) }
                        onSubmitted: root.radioFiltersSubmitted()
                    }

                    RefineTextInput {
                        Layout.fillWidth: true
                        placeholder: qsTr("Language (e.g. English)")
                        text: root.radioLanguage
                        onEdited: function(language) { root.radioLanguageSelected(language) }
                        onSubmitted: root.radioFiltersSubmitted()
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        model: ["ALL", "electronic", "pop", "rock", "jazz", "classical", "lofi", "ambient", "news"]

                        Rectangle {
                            property bool isSelected: root.radioTag === modelData
                            width: tagLabel.implicitWidth + 24
                            height: 36
                            radius: 18
                            color: "transparent"
                            border.width: isSelected ? 1.5 : 1
                            border.color: isSelected ? recordRed : (tagMouse.containsMouse ? Qt.alpha(textStrong, 0.27) : root.appWindow.borderSubtle)

                            Label {
                                id: tagLabel
                                anchors.centerIn: parent
                                text: modelData.toUpperCase()
                                color: parent.isSelected ? recordRedHover : (tagMouse.containsMouse ? textPrimary : textSecondary)
                                font.family: monoFont
                                font.pixelSize: 11
                                font.weight: parent.isSelected ? Font.Bold : Font.DemiBold
                            }

                            PressArea {
                                id: tagMouse
                                anchors.fill: parent
                                name: modelData
                                Accessible.role: Accessible.RadioButton
                                Accessible.checkable: true
                                Accessible.checked: parent.isSelected
                                onClicked: root.radioTagSelected(modelData)
                            }
                        }
                    }
                }
            }

            Rectangle { visible: sortSection.visible; Layout.fillWidth: true; Layout.preferredHeight: 1; color: borderVariant }

            ColumnLayout {
                id: sortSection
                // Recently added is always newest first.
                visible: root.activeTab !== "songs" || root.currentFilter !== "RECENTLY_ADDED"
                Layout.fillWidth: true
                spacing: 8

                Label {
                    text: qsTr("SORT BY")
                    color: silverDim
                    font.family: monoFont
                    font.pixelSize: 10
                    font.weight: Font.Bold
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Repeater {
                        model: {
                            if (root.activeTab === "radio") return [
                                { id: "votes", label: qsTr("Popularity"), icon: "radio", isNumeric: true },
                                { id: "clicktrend", label: qsTr("Trending"), icon: "radio", isNumeric: true },
                                { id: "name", label: qsTr("Station Name"), icon: "arrow-up-down", isNumeric: false },
                                { id: "country", label: qsTr("Country"), icon: "globe", isNumeric: false },
                                { id: "bitrate", label: qsTr("Bitrate"), icon: "audio-lines", isNumeric: true }
                            ]
                            if (root.activeTab === "songs") return [
                                { id: "title", label: qsTr("Title"), icon: "arrow-up-down", isNumeric: false },
                                { id: "artist", label: qsTr("Artist"), icon: "mic", isNumeric: false },
                                { id: "album", label: qsTr("Album"), icon: "disc", isNumeric: false },
                                { id: "duration", label: qsTr("Duration"), icon: "clock", isNumeric: true }
                            ]
                            if (root.activeTab === "artists") return [
                                { id: "name", label: qsTr("Artist Name"), icon: "mic", isNumeric: false },
                                { id: "count", label: qsTr("Song Count"), icon: "list", isNumeric: true }
                            ]
                            if (root.activeTab === "albums") return [
                                { id: "album", label: qsTr("Album Title"), icon: "disc", isNumeric: false },
                                { id: "artist", label: qsTr("Artist"), icon: "mic", isNumeric: false },
                                { id: "count", label: qsTr("Song Count"), icon: "list", isNumeric: true },
                                { id: "year", label: qsTr("Year"), icon: "calendar-days", isNumeric: true },
                                { id: "duration", label: qsTr("Duration"), icon: "clock", isNumeric: true },
                                { id: "added", label: qsTr("Date Added"), icon: "plus", isNumeric: true }
                            ]
                            if (root.activeTab === "genres") return [
                                { id: "name", label: qsTr("Genre Name"), icon: "disc", isNumeric: false },
                                { id: "count", label: qsTr("Song Count"), icon: "list", isNumeric: true }
                            ]
                            return [
                                { id: "name", label: qsTr("Folder Name"), icon: "folder", isNumeric: false },
                                { id: "count", label: qsTr("Song Count"), icon: "list", isNumeric: true }
                            ]
                        }

                        Rectangle {
                            id: sortCard
                            readonly property bool isSelected: {
                                if (root.activeTab === "radio") return root.currentRadioSort === modelData.id
                                if (root.activeTab === "songs") return root.currentSongSort === modelData.id
                                if (root.activeTab === "artists") return root.currentArtistSort === modelData.id
                                if (root.activeTab === "albums") return root.currentAlbumSort === modelData.id
                                if (root.activeTab === "genres") return root.currentGenreSort === modelData.id
                                return root.currentFolderSort === modelData.id
                            }

                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            radius: 12
                            color: "transparent"
                            border.width: isSelected ? 1.5 : 1
                            border.color: isSelected ? recordRed : (sMouse.containsMouse ? Qt.alpha(textStrong, 0.27) : root.appWindow.borderSubtle)

                            Behavior on border.color { ColorAnimation { duration: 120 } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                LucideIcon {
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    icon: modelData.icon
                                    color: sortCard.isSelected ? recordRedHover : (sMouse.containsMouse ? textPrimary : textSecondary)
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    color: sortCard.isSelected ? textPrimary : textSecondary
                                    font.family: displayFont
                                    font.pixelSize: 14
                                    font.weight: sortCard.isSelected ? Font.DemiBold : Font.Normal
                                }

                                Rectangle {
                                    visible: sortCard.isSelected
                                    Layout.preferredHeight: 28
                                    Layout.preferredWidth: dirText.implicitWidth + 20
                                    radius: 14
                                    color: "transparent"
                                    border.width: 1.2
                                    border.color: recordRed

                                    Label {
                                        id: dirText
                                        anchors.centerIn: parent
                                        text: {
                                            if (modelData.isNumeric) {
                                                return root.currentSortAscending ? "1 → 9  ▲" : "9 → 1  ▼"
                                            }
                                            return root.currentSortAscending ? "A → Z  ▲" : "Z → A  ▼"
                                        }
                                        color: accentText
                                        font.family: monoFont
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.sortDirectionToggled()
                                    }
                                }
                            }

                            PressArea {
                                id: sMouse
                                anchors.fill: parent
                                name: modelData.label
                                Accessible.role: Accessible.RadioButton
                                Accessible.checkable: true
                                Accessible.checked: sortCard.isSelected
                                Accessible.description: !sortCard.isSelected ? "" : root.currentSortAscending ? qsTr("Ascending") : qsTr("Descending")
                                onClicked: {
                                    if (sortCard.isSelected) {
                                        root.sortDirectionToggled()
                                    } else {
                                        root.sortSelected(modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }
            }
}
