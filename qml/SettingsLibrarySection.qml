import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    property int trackCount: 0
    property var libraryFolders: []
    property var excludedFolders: []
    property bool ignoreShortClips: false
    property int shortClipSeconds: 30
    property string songSortMetric: "title"

    signal addLibraryFolderRequested()
    signal removeLibraryFolderRequested(string path)
    signal addExcludeRequested()
    signal removeExcludeRequested(string path)
    signal ignoreShortClipsSelected(bool value)
    signal shortClipSecondsSelected(int value)
    signal songSortSelected(string value)

    Layout.fillWidth: true
    spacing: 16

    SectionLabel { text: qsTr("Audio Folders") }

    SettingCard {
        SettingRow {
            iconName: "folder"
            title: qsTr("Audio Folders")
            subtitle: root.libraryFolders.length > 0
                      ? (qsTr("%n folder(s)", "", root.libraryFolders.length) + "  •  " + qsTr("%n song(s)", "", root.trackCount))
                      : qsTr("%n track(s) loaded from library", "", root.trackCount)

            SettingButton {
                text: qsTr("Add folder")
                onClicked: root.addLibraryFolderRequested()
            }
        }

        SettingsPathList {
            paths: root.libraryFolders
            onRemoveRequested: path => {
                removeFolderConfirm.path = path
                removeFolderConfirm.open()
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "eye-off"
            title: qsTr("Excluded Folders")
            subtitle: root.excludedFolders.length === 0 ? qsTr("No exclusions. Every subfolder is scanned") : qsTr("%n folder(s) hidden from the library", "", root.excludedFolders.length)

            SettingButton {
                text: qsTr("Exclude folder")
                onClicked: root.addExcludeRequested()
            }
        }

        SettingsPathList {
            paths: root.excludedFolders
            onRemoveRequested: path => root.removeExcludeRequested(path)
        }

        SettingDivider {}

        SettingRow {
            iconName: "refresh-cw"
            title: qsTr("Scan Automatically")
            subtitle: library.autoScan ? qsTr("Look for new and changed songs at launch and when folders change")
                                       : qsTr("The library changes only when you scan")

            SettingButton {
                visible: !library.autoScan
                text: qsTr("Scan Now")
                onClicked: library.scanNow()
            }

            SettingSwitch {
                checked: library.autoScan
                onToggled: val => library.autoScan = val
            }
        }
    }

    ConfirmPopup {
        id: removeFolderConfirm
        property string path: ""
        iconName: "folder"
        title: qsTr("Remove This Folder?")
        subtitle: path
        message: qsTr("Its songs leave your library. The files stay where they are.")
        confirmText: qsTr("Remove")
        destructive: true
        onConfirmed: root.removeLibraryFolderRequested(path)
    }

    SectionLabel { text: qsTr("Library Filtering") }

    SettingCard {
        SettingRow {
            iconName: "clock"
            title: qsTr("Ignore Short Clips")
            subtitle: qsTr("Hide audio tracks shorter than %n second(s) from library and search", "", root.shortClipSeconds)

            SettingSwitch {
                checked: root.ignoreShortClips
                onToggled: val => root.ignoreShortClipsSelected(val)
            }
        }

        SettingDivider { visible: root.ignoreShortClips }

        SettingChoiceGroup {
            visible: root.ignoreShortClips
            iconName: "clock"
            title: qsTr("Shortest Song Kept")
            options: [
                { value: "30", label: qsTr("30 s") },
                { value: "60", label: qsTr("1 min") },
                { value: "90", label: qsTr("90 s") },
                { value: "120", label: qsTr("2 min") },
                { value: "180", label: qsTr("3 min") }
            ]
            selectedValue: String(root.shortClipSeconds)
            onOptionSelected: val => root.shortClipSecondsSelected(Number(val))
        }
    }

    SectionLabel { text: qsTr("Sorting") }

    SettingCard {
        SettingChoiceGroup {
            iconName: "arrow-up-down"
            title: qsTr("Default Library Sort")
            subtitle: qsTr("Default track order for songs listing")
            options: [
                { value: "title", label: qsTr("Title") },
                { value: "artist", label: qsTr("Artist") },
                { value: "album", label: qsTr("Album") },
                { value: "duration", label: qsTr("Duration") }
            ]
            selectedValue: root.songSortMetric
            onOptionSelected: val => root.songSortSelected(String(val))
        }

    }
}
