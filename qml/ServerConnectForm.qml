import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var appWindow
    required property var streamingController
    required property string protocol
    required property string serviceLabel
    required property string serviceColor
    required property string description
    required property string urlPlaceholder

    readonly property bool connecting: protocol === "jellyfin" ? appWindow.jellyfinConnecting : appWindow.subsonicConnecting
    readonly property string errorText: protocol === "jellyfin" ? appWindow.jellyfinError : appWindow.subsonicError
    readonly property bool quickConnecting: protocol === "jellyfin" && streamingController.jellyfinQuickConnecting
    readonly property string quickConnectCode: protocol === "jellyfin" ? streamingController.jellyfinQuickConnectCode : ""
    property bool useAppKey: false
    property bool trustCert: false
    // The away address shown was saved for the saved server, rather than typed for the one being connected.
    property bool awayAddressSaved: true
    // The sign-in this form started last and its address, to run again as it was once its certificate is approved.
    property var retrySignIn: null
    property string signInUrl: ""

    spacing: 14

    function loadSavedConnection() {
        const saved = root.streamingController.serverConfigSnapshot()
        if (!serverUrl.text) serverUrl.text = saved[root.protocol + "/url"] || ""
        if (!serverUser.text) serverUser.text = saved[root.protocol + "/username"] || ""
        if (!serverAwayUrl.text) serverAwayUrl.text = saved[root.protocol + "/awayUrl"] || ""
        root.useAppKey = Boolean(saved[root.protocol + "/usesAppKey"])
        root.trustCert = Boolean(saved[root.protocol + "/trustCert"])
    }

    function setError(msg) {
        if (protocol === "jellyfin") appWindow.jellyfinError = msg
        else appWindow.subsonicError = msg
    }

    // Plain HTTP beyond the home network sends the password as readable text, so it's confirmed first.
    function confirmUnencrypted(action) {
        if (!streamingController.isUnencryptedPublicUrl(serverUrl.text) && !streamingController.isUnencryptedPublicUrl(serverAwayUrl.text))
            return true
        unencryptedConfirm.pendingAction = action
        unencryptedConfirm.open()
        return false
    }

    function saveAwayUrl() {
        // An away address belongs to its server, so connecting a different one doesn't carry it over.
        if (awayAddressSaved && !streamingController.isSavedServer(protocol, serverUrl.text))
            serverAwayUrl.text = ""
        const saved = streamingController.setAwayUrl(protocol, serverAwayUrl.text)
        setError(saved ? "" : qsTr("Check the away address."))
        return saved
    }

    // Both sign-ins stage the away address in the same place, so only one runs at a time.
    readonly property bool signingIn: connecting || quickConnecting

    function doConnect(confirmed) {
        if (signingIn) return
        const url = serverUrl.text.trim()
        const username = serverUser.text.trim()
        const password = serverPassword.text
        const appKey = serverAppKey.text.trim()
        // Only Subsonic signs in with an app key; the flag can be left on from it after switching to Jellyfin.
        const withAppKey = root.useAppKey && protocol === "subsonic"
        if (withAppKey ? !url || !appKey : !url || !username || !password) {
            setError(withAppKey ? qsTr("Enter server URL and app key.") : qsTr("Enter server URL, username, and password."))
            return
        }
        if (!confirmed && !confirmUnencrypted(() => doConnect(true))) return
        if (!saveAwayUrl()) return
        const trust = root.trustCert
        signIn(url, () => {
            if (withAppKey) { appWindow.subsonicConnecting = true; streamingController.connectSubsonicWithKey(url, appKey, trust); return }
            if (protocol === "jellyfin") { appWindow.jellyfinConnecting = true; streamingController.connectJellyfin(url, username, password, trust) }
            else { appWindow.subsonicConnecting = true; streamingController.connectSubsonic(url, username, password, trust) }
        })
    }

    function signIn(url, start) {
        root.signInUrl = url
        root.retrySignIn = start
        start()
    }


    RowLayout {
        spacing: 12

        LucideIcon {
            Layout.preferredWidth: 22
            Layout.preferredHeight: 22
            icon: root.protocol
            preserveColor: true
        }

        ColumnLayout {
            spacing: 2

            OverlineLabel {
                text: root.serviceLabel
                color: root.serviceColor
            }

            Label {
                text: qsTr("Connect your server")
                color: textPrimary
                font.family: displayFont
                font.pixelSize: 18
                font.weight: Font.Bold
            }
        }
    }

    Label {
        Layout.fillWidth: true
        text: root.description
        color: textSecondary
        font.family: bodyFont
        font.pixelSize: 12
        wrapMode: Text.WordWrap
    }

    Rectangle { Layout.fillWidth: true; height: 1; color: borderSubtle }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6

        Label { text: qsTr("Server Address"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

        RefineTextInput {
            id: serverUrl
            Layout.fillWidth: true
            placeholder: root.urlPlaceholder
            accessibleName: qsTr("Server address")
            text: { const s = root.streamingController.serverConfigSnapshot(); return s[root.protocol + "/url"] || "" }
            onSubmitted: (root.useAppKey ? serverAppKey : serverUser).forceActiveFocus()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 6

        Label { text: qsTr("Away Address (optional)"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

        RefineTextInput {
            id: serverAwayUrl
            Layout.fillWidth: true
            placeholder: "https://music.example.com"
            accessibleName: qsTr("Away address")
            text: { const s = root.streamingController.serverConfigSnapshot(); return s[root.protocol + "/awayUrl"] || "" }
            onEdited: root.awayAddressSaved = false
            onSubmitted: (root.useAppKey ? serverAppKey : serverUser).forceActiveFocus()
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Used when the address above doesn't answer, such as when you're away from home. CassetteCat switches between them by itself.")
            color: textSecondary
            font.family: bodyFont
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: root.useAppKey
        spacing: 6

        Label { text: qsTr("App Key"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

        RefineTextInput {
            id: serverAppKey
            Layout.fillWidth: true
            placeholder: qsTr("Your app key")
            accessibleName: qsTr("App key")
            echoMode: TextInput.Password
            isPassword: true
            onSubmitted: root.doConnect()
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Make a key for this computer in your server's settings. CassetteCat keeps the key, never your password, and you can revoke it there at any time.")
            color: textSecondary
            font.family: bodyFont
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        // Quick Connect signs in without them.
        visible: !root.useAppKey && !root.quickConnecting
        spacing: 6

        Label { text: qsTr("Username"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

        RefineTextInput {
            id: serverUser
            Layout.fillWidth: true
            placeholder: qsTr("Your username")
            accessibleName: qsTr("Username")
            text: { const s = root.streamingController.serverConfigSnapshot(); return s[root.protocol + "/username"] || "" }
            onSubmitted: serverPassword.forceActiveFocus()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: !root.useAppKey && !root.quickConnecting
        spacing: 6

        Label { text: qsTr("Password"); color: textSecondary; font.family: monoFont; font.pixelSize: 10; font.weight: Font.DemiBold; font.letterSpacing: 0.8 }

        RefineTextInput {
            id: serverPassword
            Layout.fillWidth: true
            placeholder: qsTr("Your password")
            accessibleName: qsTr("Password")
            echoMode: TextInput.Password
            isPassword: true
            onSubmitted: root.doConnect()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        SettingSwitch {
            id: trustCertSwitch
            checked: root.trustCert
            Accessible.name: qsTr("Trust self-signed certificate")
            onToggled: val => {
                root.trustCert = val
                appSettings.setValue("stream/" + root.protocol + "TrustCert", val)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            Label {
                text: qsTr("Trust self-signed certificate")
                color: textPrimary
                font.family: bodyFont
                font.pixelSize: 13
                font.weight: Font.Medium
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Allow connecting to servers with self-signed or private CA certificates")
                color: textSecondary
                font.family: bodyFont
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }

    Label {
        Layout.fillWidth: true
        visible: root.errorText.length > 0
        text: root.errorText
        color: accentText
        font.family: bodyFont
        font.pixelSize: 12
        wrapMode: Text.WordWrap
    }

    SettingCard {
        Layout.fillWidth: true
        visible: root.quickConnecting && root.quickConnectCode.length > 0

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            Label {
                Layout.fillWidth: true
                text: qsTr("Enter this code in the Jellyfin app")
                color: textPrimary
                font.family: bodyFont
                font.pixelSize: 12
            }

            Label {
                Layout.fillWidth: true
                text: root.quickConnectCode
                color: root.serviceColor
                font.family: monoFont
                font.pixelSize: 28
                font.weight: Font.Bold
                horizontalAlignment: Text.AlignHCenter
            }

            SettingButton {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Cancel")
                onClicked: root.streamingController.cancelJellyfinQuickConnect()
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        SettingButton {
            visible: !root.quickConnecting
            Layout.preferredWidth: 124
            Layout.preferredHeight: 40
            Layout.alignment: Qt.AlignLeft
            text: root.connecting ? qsTr("Connecting…") : qsTr("Connect")
            iconName: root.connecting ? "rotate-ccw" : "plug"
            accessibleName: qsTr("Connect to server")
            onClicked: root.doConnect()
        }

        SettingButton {
            visible: root.protocol === "jellyfin" && !root.quickConnecting
            enabled: !root.connecting
            Layout.preferredWidth: 142
            Layout.preferredHeight: 40
            text: qsTr("Quick Connect")
            iconName: "key-round"
            accessibleName: qsTr("Connect with Jellyfin Quick Connect")
            onClicked: {
                const start = () => {
                    if (root.signingIn || !root.saveAwayUrl()) return
                    const url = serverUrl.text.trim()
                    const trust = root.trustCert
                    root.signIn(url, () => root.streamingController.startJellyfinQuickConnect(url, trust))
                }
                if (root.confirmUnencrypted(start)) start()
            }
        }

        SettingButton {
            visible: root.protocol === "subsonic"
            Layout.preferredHeight: 40
            text: root.useAppKey ? qsTr("Use Password") : qsTr("Use App Key")
            iconName: root.useAppKey ? "shield" : "key-round"
            accessibleName: root.useAppKey ? qsTr("Sign in with a password") : qsTr("Sign in with an app key")
            onClicked: root.useAppKey = !root.useAppKey
        }

        Item { Layout.fillWidth: true }

        LucideIcon { Layout.preferredWidth: 13; Layout.preferredHeight: 13; icon: "shield"; color: silverDim }

        Label {
            text: Qt.platform.os === "windows" ? qsTr("Stored securely in Windows Credential Locker") : qsTr("Stored securely in your system's keyring")
            color: silverDim
            font.family: bodyFont
            font.pixelSize: 11
        }
    }

    Component.onCompleted: root.loadSavedConnection()
    // Each service has its own server and sign-in, so nothing typed for the other one is kept.
    onProtocolChanged: {
        for (const field of [serverUrl, serverUser, serverPassword, serverAppKey, serverAwayUrl]) field.text = ""
        root.awayAddressSaved = true
        root.retrySignIn = null
        root.loadSavedConnection()
    }

    Connections {
        target: root.streamingController
        function onCertificateApprovalNeeded(host, fingerprint, server) {
            if (!root.visible || !root.retrySignIn) return
            // An earlier sign-in, cancelled or left on the other service's page, can still ask about its own server.
            if (!root.streamingController.isSameServer(root.protocol, root.signInUrl, server)) return
            certificateConfirm.host = host
            certificateConfirm.fingerprint = fingerprint
            certificateConfirm.open()
        }
    }

    ConfirmPopup {
        id: certificateConfirm
        property string host: ""
        property string fingerprint: ""
        title: qsTr("Trust this certificate?")
        subtitle: host
        message: qsTr("Nothing has been sent yet. Only continue if this SHA-256 fingerprint matches the one on your server:") + "\n\n" + (fingerprint.match(/.{1,24}/g) || []).join("\n")
        iconName: "shield"
        confirmText: qsTr("Trust and connect")
        onConfirmed: {
            root.streamingController.approveCertificate(fingerprint)
            if (!root.signingIn) root.retrySignIn()
        }
    }

    ConfirmPopup {
        id: unencryptedConfirm
        property var pendingAction: null
        title: qsTr("Connect without encryption?")
        subtitle: ""
        message: qsTr("This address uses plain HTTP and isn't on your home network, so your password and music travel unencrypted. Use an https:// address if your server has one.")
        iconName: "shield"
        confirmText: qsTr("Connect anyway")
        onConfirmed: pendingAction()
    }
}
