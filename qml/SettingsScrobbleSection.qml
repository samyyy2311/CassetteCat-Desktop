import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root

    property bool offlineBlackout: false
    property bool listenBrainzEnabled: false
    property string listenBrainzUser: ""
    property bool listenBrainzConnected: false

    property bool libreFmEnabled: false
    property string libreFmUser: ""
    property bool libreFmConnected: false

    property bool lastFmEnabled: false
    property string lastFmUser: ""
    property bool lastFmConnected: false

    signal listenBrainzEnabledToggled(bool value)
    signal disconnectListenBrainzRequested()
    signal libreFmEnabledToggled(bool value)
    signal disconnectLibreFmRequested()
    signal lastFmEnabledToggled(bool value)
    signal disconnectLastFmRequested()
    signal loveLikedSongsRequested()

    Layout.fillWidth: true
    spacing: 16

    SectionLabel { text: qsTr("Scrobbler Services") }

    SettingCard {
        SettingRow {
            iconName: "listenbrainz"
            preserveIconColor: true
            iconSize: 22
            title: root.listenBrainzConnected
                   ? ("ListenBrainz (@" + root.listenBrainzUser + ")")
                   : "ListenBrainz"
            subtitle: !root.listenBrainzConnected ? qsTr("Connect your ListenBrainz profile using a User Token")
                      : services.listenBrainzProblem !== "" ? services.listenBrainzProblem
                      : qsTr("Open music database run by the MetaBrainz Foundation")

            RowLayout {
                spacing: 10

                SettingSwitch {
                    visible: root.listenBrainzConnected
                    enabled: !root.offlineBlackout
                    checked: root.listenBrainzEnabled
                    onToggled: val => root.listenBrainzEnabledToggled(val)
                }

                SettingButton {
                    visible: root.listenBrainzConnected
                    text: qsTr("Disconnect")
                    destructive: true
                    onClicked: disconnectConfirm.ask("ListenBrainz", root.disconnectListenBrainzRequested)
                }

                SettingButton {
                    visible: !root.listenBrainzConnected
                    text: qsTr("Connect")
                    primary: true
                    iconName: "plug"
                    enabled: !root.offlineBlackout
                    onClicked: accountDialog.openFor("listenbrainz")
                }
            }
        }

        SettingDivider {}

        SettingRow {
            iconName: "librefm"
            preserveIconColor: true
            iconSize: 22
            title: root.libreFmConnected
                   ? ("Libre.fm (@" + root.libreFmUser + ")")
                   : "Libre.fm"
            subtitle: services.scrobbleSignInNeeded.includes("librefm") ? qsTr("Log in again to send what you've played since")
                      : root.libreFmConnected
                      ? qsTr("Free software music scrobbling powered by GNU FM")
                      : qsTr("Log in with your Libre.fm username and password")

            RowLayout {
                spacing: 10

                SettingSwitch {
                    visible: root.libreFmConnected
                    enabled: !root.offlineBlackout
                    checked: root.libreFmEnabled
                    onToggled: val => root.libreFmEnabledToggled(val)
                }

                SettingButton {
                    visible: root.libreFmConnected
                    text: qsTr("Disconnect")
                    destructive: true
                    onClicked: disconnectConfirm.ask("Libre.fm", root.disconnectLibreFmRequested)
                }

                SettingButton {
                    visible: !root.libreFmConnected || services.scrobbleSignInNeeded.includes("librefm")
                    text: qsTr("Connect")
                    primary: true
                    iconName: "plug"
                    enabled: !root.offlineBlackout
                    onClicked: accountDialog.openFor("librefm")
                }
            }
        }

        SettingDivider { visible: lastFmRow.visible }

        SettingRow {
            id: lastFmRow
            visible: services.lastFmAvailable()
            iconName: "lastfm"
            preserveIconColor: true
            iconSize: 22
            title: root.lastFmConnected
                   ? ("Last.fm (@" + root.lastFmUser + ")")
                   : "Last.fm"
            subtitle: services.scrobbleSignInNeeded.includes("lastfm") ? qsTr("Log in again to send what you've played since")
                      : root.lastFmConnected
                      ? qsTr("Scrobbles what you play to your Last.fm profile. Likes aren't sent to Last.fm. It only accepts plays from this app now.")
                      : qsTr("Log in with your Last.fm username and password")

            RowLayout {
                spacing: 10

                SettingSwitch {
                    visible: root.lastFmConnected
                    enabled: !root.offlineBlackout
                    checked: root.lastFmEnabled
                    onToggled: val => root.lastFmEnabledToggled(val)
                }

                SettingButton {
                    visible: root.lastFmConnected
                    text: qsTr("Disconnect")
                    destructive: true
                    onClicked: disconnectConfirm.ask("Last.fm", root.disconnectLastFmRequested)
                }

                SettingButton {
                    visible: !root.lastFmConnected || services.scrobbleSignInNeeded.includes("lastfm")
                    text: qsTr("Connect")
                    primary: true
                    iconName: "plug"
                    enabled: !root.offlineBlackout
                    onClicked: accountDialog.openFor("lastfm")
                }
            }
        }
    }

    SettingCard {
        visible: root.listenBrainzConnected || root.libreFmConnected

        SettingRow {
            iconName: "heart"
            title: qsTr("Sync Likes")
            subtitle: services.lovesLeft > 0
                      ? qsTr("%n love(s) left to send", "", services.lovesLeft)
                      : qsTr("Songs you like are marked as loved on your accounts. Sync adds the ones you liked before")

            SettingButton {
                text: qsTr("Sync")
                enabled: !root.offlineBlackout && services.lovesLeft === 0
                onClicked: root.loveLikedSongsRequested()
            }
        }
    }

    ConfirmPopup {
        id: disconnectConfirm
        property string account: ""
        property var disconnectAccount: null
        function ask(name, action) {
            account = name
            disconnectAccount = action
            open()
        }
        iconName: "plug"
        title: qsTr("Disconnect %1?").arg(account)
        message: qsTr("Songs still waiting to be sent to this account won't be.")
        confirmText: qsTr("Disconnect")
        onConfirmed: disconnectAccount()
    }

    AppDialog {
        id: accountDialog
        maxWidth: 460

        property string service: "listenbrainz"
        readonly property bool isListenBrainz: service === "listenbrainz"
        readonly property string serviceName: service === "lastfm" ? "Last.fm" : "Libre.fm"
        property bool isBusy: false
        property string errorMessage: ""

        function openFor(serviceId) {
            service = serviceId
            errorMessage = ""
            isBusy = false
            lbTokenInput.text = ""
            libreUserInput.text = ""
            librePassInput.text = ""
            open()
            if (serviceId === "listenbrainz") {
                lbTokenInput.forceActiveFocus()
            } else {
                libreUserInput.forceActiveFocus()
            }
        }

        contentItem: ColumnLayout {
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                LucideIcon {
                    icon: accountDialog.service
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    preserveColor: true
                }

                Label {
                    text: qsTr("Connect %1").arg(accountDialog.isListenBrainz ? "ListenBrainz" : accountDialog.serviceName)
                    color: textPrimary
                    font.family: displayFont
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                }
            }

            Label {
                Layout.fillWidth: true
                text: accountDialog.isListenBrainz
                      ? qsTr("Paste your ListenBrainz User Token to enable scrobbling.")
                      : qsTr("Log in with your %1 account credentials.").arg(accountDialog.serviceName)
                color: textSecondary
                font.family: displayFont
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: accountDialog.isListenBrainz
                spacing: 8

                RefineTextInput {
                    id: lbTokenInput
                    Layout.fillWidth: true
                    placeholder: qsTr("User Token")
                    enabled: !accountDialog.isBusy
                    onSubmitted: if (submitBtn.enabled) submitBtn.clicked()
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    LucideIcon {
                        icon: "external-link"
                        Layout.preferredWidth: 12
                        Layout.preferredHeight: 12
                        color: recordRedHover
                    }

                    Label {
                        text: qsTr("Get user token from ListenBrainz website")
                        color: accentText
                        font.family: displayFont
                        font.pixelSize: 11
                        font.underline: mouseLink.containsMouse

                        MouseArea {
                            id: mouseLink
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: services.openExternalUrl("https://listenbrainz.org/profile/")
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !accountDialog.isListenBrainz
                spacing: 10

                RefineTextInput {
                    id: libreUserInput
                    Layout.fillWidth: true
                    placeholder: qsTr("Username")
                    enabled: !accountDialog.isBusy
                    onSubmitted: librePassInput.forceActiveFocus()
                }

                RefineTextInput {
                    id: librePassInput
                    Layout.fillWidth: true
                    placeholder: qsTr("Password")
                    isPassword: true
                    enabled: !accountDialog.isBusy
                    onSubmitted: if (submitBtn.enabled) submitBtn.clicked()
                }
            }

            Label {
                Layout.fillWidth: true
                visible: accountDialog.errorMessage.length > 0
                text: accountDialog.errorMessage
                color: accentText
                font.family: displayFont
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8
                spacing: 10

                Item { Layout.fillWidth: true }

                SettingButton {
                    text: qsTr("Cancel")
                    enabled: !accountDialog.isBusy
                    onClicked: accountDialog.close()
                }

                SettingButton {
                    id: submitBtn
                    text: {
                        if (accountDialog.isBusy) {
                            return accountDialog.isListenBrainz ? qsTr("Validating...") : qsTr("Logging in...")
                        }
                        return accountDialog.isListenBrainz ? qsTr("Connect") : qsTr("Log In")
                    }
                    primary: true
                    enabled: {
                        if (accountDialog.isBusy) return false
                        if (accountDialog.isListenBrainz) {
                            return lbTokenInput.text.trim().length > 0
                        }
                        return libreUserInput.text.trim().length > 0 && librePassInput.text.trim().length > 0
                    }
                    onClicked: {
                        accountDialog.isBusy = true
                        accountDialog.errorMessage = ""
                        if (accountDialog.isListenBrainz) {
                            services.validateListenBrainzToken(lbTokenInput.text.trim())
                        } else {
                            services.authenticateScrobbleAccount(accountDialog.service, libreUserInput.text.trim(),
                                                                 librePassInput.text)
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: services

        function onListenBrainzValidationFinished(valid, userName, error) {
            if (accountDialog.service === "listenbrainz") {
                accountDialog.isBusy = false
                if (valid) {
                    accountDialog.close()
                } else {
                    accountDialog.errorMessage = error.length ? error : qsTr("Invalid user token or authentication failed")
                }
            }
        }

        function onScrobbleAccountAuthFinished(service, success, userName, error) {
            if (accountDialog.service === service) {
                accountDialog.isBusy = false
                if (success) {
                    accountDialog.close()
                } else {
                    accountDialog.errorMessage = error.length ? error : qsTr("Invalid username or password")
                }
            }
        }
    }
}
