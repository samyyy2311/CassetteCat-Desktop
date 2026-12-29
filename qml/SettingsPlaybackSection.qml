import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    property bool resumeQueueOnLaunch: true
    property bool autoplayEnabled: false
    property bool autoplayEverySource: false
    property string sleepTimerMode: "off"
    property string sleepTimerStatus: qsTr("Off")
    property bool sleepFadeOut: true
    // The streaming controller saves it, as it builds stream links.
    property int streamQuality: streaming.serverConfigSnapshot()["quality/normal"] || 0
    property int meteredStreamQuality: streaming.serverConfigSnapshot()["quality/metered"] || 0
    readonly property var qualityOptions: [
        { value: "0", label: qsTr("Original") },
        { value: "320", label: qsTr("320 kbps") },
        { value: "256", label: qsTr("256 kbps") },
        { value: "192", label: qsTr("192 kbps") },
        { value: "128", label: qsTr("128 kbps") }
    ]

    signal resumeQueueOnLaunchSelected(bool value)
    signal autoplaySelected(bool value)
    signal autoplayEverySourceSelected(bool value)
    signal sleepTimerSelected(string value)
    signal sleepTimerCancelled()
    signal sleepFadeOutSelected(bool value)
    property var downloadRules: ({})
    readonly property bool serverConnected: streaming.subsonicConnected || streaming.jellyfinConnected
    signal downloadRulesSelected(var value)
    signal downloadsRemoveRequested()

    function setDownloadRule(key, value) {
        const rules = Object.assign({}, downloadRules)
        rules[key] = value
        downloadRulesSelected(rules)
    }

    function sizeText(bytes) {
        const mb = bytes / (1024 * 1024)
        return mb >= 1000 ? qsTr("%1 GB").arg((mb / 1024).toFixed(1)) : qsTr("%1 MB").arg(mb.toFixed(mb < 10 ? 1 : 0))
    }

    Layout.fillWidth: true
    spacing: 16

    SectionLabel { text: qsTr("Queue & Playback") }

    SettingCard {
        SettingRow {
            iconName: "rotate-ccw"
            title: qsTr("Resume Queue on Launch")
            subtitle: qsTr("Restore active track, queue, and playback position")

            SettingSwitch {
                checked: root.resumeQueueOnLaunch
                onToggled: val => root.resumeQueueOnLaunchSelected(val)
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "shuffle"
            title: qsTr("Autoplay")
            subtitle: qsTr("Keep playing similar songs when the queue ends")

            SettingSwitch {
                checked: root.autoplayEnabled
                onToggled: val => root.autoplaySelected(val)
            }
        }

        SettingChoiceGroup {
            visible: streaming.subsonicConnected || streaming.jellyfinConnected
            iconName: "list-music"
            title: qsTr("Similar Songs From")
            subtitle: qsTr("For Autoplay and Instant Mix")
            options: [
                { value: false, label: qsTr("Same Source") },
                { value: true, label: qsTr("Everything") }
            ]
            selectedValue: root.autoplayEverySource
            onOptionSelected: value => root.autoplayEverySourceSelected(value)
        }
    }

    SectionLabel { text: qsTr("Streaming") }

    SettingCard {
        SettingChoiceGroup {
            iconName: "audio-lines"
            title: qsTr("Stream Quality")
            subtitle: qsTr("How good songs from your server sound")
            options: root.qualityOptions
            selectedValue: String(root.streamQuality)
            onOptionSelected: val => {
                root.streamQuality = Number(val)
                streaming.setStreamQuality(false, root.streamQuality)
            }
        }

        SettingDivider {}

        SettingChoiceGroup {
            iconName: "smartphone"
            title: qsTr("On Metered Connections")
            subtitle: qsTr("Such as your phone's hotspot. A lower quality uses less data")
            options: root.qualityOptions
            selectedValue: String(root.meteredStreamQuality)
            onOptionSelected: val => {
                root.meteredStreamQuality = Number(val)
                streaming.setStreamQuality(true, root.meteredStreamQuality)
            }
        }
    }

    SectionLabel {
        visible: root.serverConnected || streaming.downloadedCount > 0
        text: qsTr("Downloads")
    }

    SettingCard {
        visible: root.serverConnected || streaming.downloadedCount > 0

        SettingRow {
            iconName: "heart"
            title: qsTr("Liked Songs")
            subtitle: qsTr("Keep the server songs you like on this computer")

            SettingSwitch {
                Accessible.name: qsTr("Download Liked Songs")
                checked: root.downloadRules.liked === true
                onToggled: val => root.setDownloadRule("liked", val)
            }
        }

        SettingDivider {}

        SettingChoiceGroup {
            iconName: "list-music"
            title: qsTr("Most Played")
            subtitle: qsTr("The server songs you play most")
            forceMenu: true
            options: [
                { value: "0", label: qsTr("Off") },
                { value: "25", label: qsTr("Top 25") },
                { value: "50", label: qsTr("Top 50") },
                { value: "100", label: qsTr("Top 100") },
                { value: "250", label: qsTr("Top 250") }
            ]
            selectedValue: String(root.downloadRules.mostPlayed)
            onOptionSelected: val => root.setDownloadRule("mostPlayed", Number(val))
        }

        SettingDivider {}

        SettingChoiceGroup {
            iconName: "clock"
            title: qsTr("Recently Played")
            subtitle: qsTr("The server songs you played last, updated as you listen")
            forceMenu: true
            options: [
                { value: "0", label: qsTr("Off") },
                { value: "25", label: qsTr("Last 25") },
                { value: "50", label: qsTr("Last 50") },
                { value: "100", label: qsTr("Last 100") }
            ]
            selectedValue: String(root.downloadRules.recent)
            onOptionSelected: val => root.setDownloadRule("recent", Number(val))
        }

        SettingDivider {}

        SettingChoiceGroup {
            iconName: "audio-lines"
            title: qsTr("Download Quality")
            subtitle: qsTr("Lower takes less space. Songs already downloaded keep theirs")
            options: root.qualityOptions
            selectedValue: String(root.downloadRules.kbps)
            onOptionSelected: val => root.setDownloadRule("kbps", Number(val))
        }

        SettingDivider {}

        SettingChoiceGroup {
            iconName: "folder"
            title: qsTr("Space for Downloads")
            subtitle: qsTr("When it's full, the least wanted songs make room")
            forceMenu: true
            options: [1, 2, 5, 10, 20].map(gb => ({ value: String(gb), label: qsTr("%1 GB").arg(gb) }))
            selectedValue: String(root.downloadRules.limitGb)
            onOptionSelected: val => root.setDownloadRule("limitGb", Number(val))
        }

        SettingDivider {}

        SettingRow {
            iconName: "archive"
            title: qsTr("On This Computer")
            subtitle: {
                const saved = streaming.downloadedCount === 0 ? qsTr("No songs downloaded")
                    : streaming.downloadedCount === 1 ? qsTr("1 song · %1").arg(root.sizeText(streaming.downloadedBytes))
                    : qsTr("%1 songs · %2").arg(streaming.downloadedCount).arg(root.sizeText(streaming.downloadedBytes))
                if (streaming.downloadsWaiting === 0)
                    return saved
                return streaming.downloadsHeldBy !== "" ? saved + " · " + streaming.downloadsHeldBy
                                                        : saved + " · " + qsTr("%1 to download").arg(streaming.downloadsWaiting)
            }

            SettingButton {
                text: qsTr("Remove All")
                destructive: true
                accessibleName: qsTr("Remove all downloaded songs and turn off downloading")
                enabled: streaming.downloadedCount > 0 || streaming.downloadsWaiting > 0 || root.downloadRules.liked === true
                         || root.downloadRules.mostPlayed > 0 || root.downloadRules.recent > 0
                onClicked: removeDownloadsConfirm.open()
            }
        }
    }

    ConfirmPopup {
        id: removeDownloadsConfirm
        iconName: "archive"
        title: qsTr("Remove All Downloads?")
        subtitle: ""
        message: qsTr("Downloaded songs are deleted from this computer and downloading is turned off. They stay on your server.")
        confirmText: qsTr("Remove All")
        destructive: true
        onConfirmed: root.downloadsRemoveRequested()
    }

    SectionLabel { text: qsTr("Sleep Timer") }

    SettingCard {
        SettingChoiceGroup {
            iconName: "moon"
            title: qsTr("Sleep Timer")
            subtitle: root.sleepTimerMode === "off" ? qsTr("Stop playback automatically after a duration or track") : qsTr("Active countdown: %1").arg(root.sleepTimerStatus)
            options: [
                { value: "off", label: qsTr("Off") },
                { value: "15", label: qsTr("15 min") },
                { value: "30", label: qsTr("30 min") },
                { value: "45", label: qsTr("45 min") },
                { value: "60", label: qsTr("60 min") },
                { value: "track", label: qsTr("End of track") }
            ]
            selectedValue: root.sleepTimerMode
            onOptionSelected: val => {
                if (val === "off") {
                    root.sleepTimerCancelled()
                } else {
                    root.sleepTimerSelected(String(val))
                }
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "volume-1"
            title: qsTr("Gentle Fade-Out")
            subtitle: qsTr("Smoothly ramp down volume before stopping playback")

            SettingSwitch {
                checked: root.sleepFadeOut
                onToggled: val => root.sleepFadeOutSelected(val)
            }
        }
    }
}
