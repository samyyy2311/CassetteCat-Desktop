import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property string backupStatus: ""
    property bool backupFailed: false
    property var recordExport: ({})
    property bool logsVisible: false
    property string recentLogs: ""
    property var appWindow

    signal exportBackupRequested()
    signal importBackupRequested()
    signal clearListeningRecordRequested()
    signal exportListeningRecordRequested(bool listenBrainz)

    Layout.fillWidth: true
    spacing: 16

    SectionLabel { text: qsTr("Settings & Library Backup") }

    SettingCard {
        SettingRow {
            iconName: "save"
            title: qsTr("Configuration Backup")
            subtitle: root.backupStatus.length > 0
                      ? root.backupStatus
                      : qsTr("Export settings, favorites, saved queues, and filters as a JSON file")

            SettingButton {
                text: qsTr("Export")
                iconName: "refresh-cw"
                primary: true
                onClicked: root.exportBackupRequested()
            }

            SettingButton {
                text: qsTr("Import")
                iconName: "arrow-down"
                onClicked: root.importBackupRequested()
            }
        }

        Rectangle {
            visible: root.backupStatus.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 8
            height: 36
            radius: 8
            color: root.backupFailed ? Qt.alpha(danger, 0.2) : Qt.alpha(success, 0.15)

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                LucideIcon {
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    icon: root.backupFailed ? "shield" : "refresh-cw"
                    color: root.backupFailed ? danger : success
                }

                Label {
                    Layout.fillWidth: true
                    text: root.backupStatus
                    color: root.backupFailed ? danger : success
                    font.family: displayFont
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
            }
        }

        SettingDivider {}

        SettingChoiceGroup {
            iconName: "clock"
            title: qsTr("Auto Backup")
            subtitle: {
                const app = root.appWindow
                if (!app || app.autoBackupMode === "off") return qsTr("Save a backup on a schedule, replacing the last one")
                if (app.autoBackupProblem) return app.autoBackupProblem
                return app.autoBackupLastAt > 0
                    ? qsTr("Last backup: %1").arg(new Date(app.autoBackupLastAt).toLocaleString(Qt.locale(), Locale.ShortFormat))
                    : qsTr("No backup yet")
            }
            options: [
                { value: "off", label: qsTr("Off") },
                { value: "daily", label: qsTr("Daily") },
                { value: "weekly", label: qsTr("Weekly") },
                { value: "monthly", label: qsTr("Monthly") },
                { value: "custom", label: qsTr("Custom") }
            ]
            selectedValue: root.appWindow ? root.appWindow.autoBackupMode : "off"
            onOptionSelected: val => root.appWindow.autoBackupMode = String(val)
        }

        SettingDivider { visible: root.appWindow && root.appWindow.autoBackupMode === "custom" }

        SettingChoiceGroup {
            visible: root.appWindow && root.appWindow.autoBackupMode === "custom"
            iconName: "refresh-cw"
            title: qsTr("Back Up Every")
            options: [2, 3, 5, 10, 14, 21].map(days => ({ value: String(days), label: qsTr("%n day(s)", "", days) }))
            selectedValue: root.appWindow ? String(root.appWindow.autoBackupDays) : "3"
            onOptionSelected: val => root.appWindow.autoBackupDays = Number(val)
        }

        SettingDivider { visible: root.appWindow && root.appWindow.autoBackupMode !== "off" }

        SettingRow {
            visible: root.appWindow && root.appWindow.autoBackupMode !== "off"
            iconName: "folder"
            title: qsTr("Save To")
            subtitle: root.appWindow && root.appWindow.autoBackupFolder
                      ? library.localPath(root.appWindow.autoBackupFolder)
                      : qsTr("For Google Drive, OneDrive or Dropbox, pick a folder that app syncs.")

            SettingButton {
                text: qsTr("Choose")
                iconName: "folder"
                onClicked: root.appWindow.chooseAutoBackupFolder()
            }
        }

        SettingDivider {}

        Label {
            Layout.fillWidth: true
            Layout.topMargin: 10
            Layout.bottomMargin: 4
            wrapMode: Text.WordWrap
            text: qsTr("Importing a backup applies its saved settings and library state immediately. Passwords, secrets, and server authentication tokens are never exported.")
            color: silverDim
            font.family: bodyFont
            font.pixelSize: 11
            lineHeight: 1.3
        }
    }

    SectionLabel { text: qsTr("Listening Record") }

    SettingCard {
        SettingRow {
            iconName: "file-spreadsheet"
            title: qsTr("Export as CSV")
            subtitle: root.recordExport.message && !root.recordExport.listenBrainz ? root.recordExport.message
                      : qsTr("Every listen with its time, for spreadsheets")

            SettingButton {
                text: qsTr("Export")
                onClicked: root.exportListeningRecordRequested(false)
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "file-text"
            title: qsTr("Export for ListenBrainz")
            subtitle: root.recordExport.message && root.recordExport.listenBrainz ? root.recordExport.message
                      : qsTr("Your plays in ListenBrainz's listen format")

            SettingButton {
                text: qsTr("Export")
                onClicked: root.exportListeningRecordRequested(true)
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "rotate-ccw"
            title: qsTr("Clear Listening Record")
            subtitle: qsTr("Resets play counts, top statistics, milestones and playback history")

            SettingButton {
                text: qsTr("Clear")
                iconName: "x"
                destructive: true
                onClicked: clearRecordPopup.open()
            }
        }
    }

    ConfirmPopup {
        id: clearRecordPopup
        title: qsTr("Clear Listening Record?")
        message: qsTr("This will reset all your play counts, top statistics, and playback history. Your music library files and playlists will not be affected.")
            + (phoneRemote.pairedPhones.length > 0
               ? " " + qsTr("Your phone keeps its own copy, so clear it on the phone too.")
               : "")
        iconName: "rotate-ccw"
        confirmText: qsTr("Clear Record")
        destructive: true
        onConfirmed: root.clearListeningRecordRequested()
    }

    SectionLabel { text: qsTr("Diagnostics & Logs") }

    SettingCard {
        SettingRow {
            iconName: "archive"
            title: qsTr("Application Logs")
            subtitle: appSettings.getLogFilePath()

            SettingButton {
                text: root.logsVisible ? qsTr("Hide Logs") : qsTr("Logs")
                iconName: "list"
                onClicked: {
                    root.logsVisible = !root.logsVisible
                    if (root.logsVisible) {
                        root.recentLogs = appSettings.readRecentLogs(150)
                    }
                }
            }

            SettingButton {
                text: qsTr("Open")
                iconName: "external-link"
                onClicked: appSettings.openLogFile()
            }

            SettingButton {
                text: qsTr("Copy")
                onClicked: appSettings.copyToClipboard(appSettings.readRecentLogs(200))
            }

            SettingButton {
                text: qsTr("Clear")
                iconName: "x"
                destructive: true
                onClicked: {
                    appSettings.clearLogs()
                    root.recentLogs = appSettings.readRecentLogs(150)
                }
            }
        }

        Rectangle {
            visible: root.logsVisible
            Layout.fillWidth: true
            Layout.preferredHeight: 180
            radius: 8
            color: surfaceInput
            border.width: 0
            clip: true

            Flickable {
                anchors.fill: parent
                anchors.margins: 10
                contentWidth: logText.contentWidth
                contentHeight: logText.contentHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                ScrollBar.vertical: AutoHideScrollBar {}

                TextEdit {
                    id: logText
                    readOnly: true
                    selectByMouse: true
                    text: root.recentLogs
                    color: textPrimary
                    font.family: (typeof monoFont !== "undefined") ? monoFont : "IBM Plex Mono"
                    font.pixelSize: 11
                }
            }
        }
    }
}
