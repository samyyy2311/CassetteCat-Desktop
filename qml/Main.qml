import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Effects
import "LyricsText.js" as LyricsText
import "QueueOrder.js" as QueueOrder
import "Backup.js" as Backup
import "ImportedPlaylists.js" as ImportedPlaylists
import "LibraryTidy.js" as LibraryTidy
import "LikesSync.js" as LikesSync
import "RecordPeriods.js" as RecordPeriods

ApplicationWindow {
    id: window
    visible: true
    width: 1280
    height: 800
    minimumWidth: 720
    minimumHeight: 480
    title: Qt.application.name
    color: surfaceBase
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint | Qt.WindowCloseButtonHint

    readonly property var accentPresets: [
        { id: "recordRed", label: qsTr("Red"), base: "#C23B30", hover: "#D64337" },
        { id: "amber", label: qsTr("Amber"), base: "#F59E0B", hover: "#FBBF24" },
        { id: "cyan", label: qsTr("Cyan"), base: "#06B6D4", hover: "#22D3EE" },
        { id: "emerald", label: qsTr("Green"), base: "#10B981", hover: "#34D399" },
        { id: "magenta", label: qsTr("Pink"), base: "#EC4899", hover: "#F472B6" },
        { id: "silver", label: qsTr("Mono"), base: "#C4C4C0", hover: "#E5E5E3" }
    ]
    property string accentName: "recordRed"
    property string customAccentColor: accentPresets[0].base
    readonly property var accentPreset: accentPresets.find(preset => preset.id === accentName) || accentPresets[0]
    readonly property color recordRed: accentName === "custom" ? Qt.color(customAccentColor) : accentPreset.base
    // Moved towards the text colour only as far as needed for 4.5:1 on page and cards.
    readonly property color accentText: {
        const luminance = c => {
            const lin = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
            return 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b)
        }
        const contrast = (a, b) => (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05)
        const page = luminance(surfaceBase), card = luminance(surfaceCard)
        let shade = recordRed
        for (let step = 0; step < 12 && Math.min(contrast(luminance(shade), page), contrast(luminance(shade), card)) < 4.5; ++step)
            shade = Qt.tint(shade, Qt.alpha(textStrong, 0.15))
        return shade
    }
    readonly property color recordRedHover: accentName === "custom" ? Qt.lighter(Qt.color(customAccentColor), 1.15) : accentPreset.hover
    property string appTheme: "black"
    property string systemDarkTheme: "black"
    readonly property string shownTheme: appTheme !== "system" ? appTheme
        : Qt.styleHints.colorScheme === Qt.ColorScheme.Light ? "light" : systemDarkTheme
    readonly property bool lightTheme: shownTheme === "light"
    // A light colour washes art out faster than black, so Light uses less.
    readonly property real artTint: lightTheme ? 0.4 : 1
    readonly property real artShade: lightTheme ? 0 : 1
    readonly property var themeColors: {
        const themes = {
            black: { base: "#000000", sidebar: "#000000", dock: "#080808", card: "#111111", cardHover: "#1C1C1C",
                     elevated: "#1C1C1C", input: "#111111", tag: "#1C1C1C", selected: "#1C1C1C",
                     silver: "#C4C4C0", silverDim: "#918E88", text: "#F5F0EC", textStrong: "#FFFFFF", textSecondary: "#A8A49E",
                     line: "#FFFFFF", capTop: "#1C1C1C", capBottom: "#000000", capBorder: "#393939", capBorderHover: "#6E6E6E",
                     menuTop: "#161616", menuBottom: "#080808" },
            dark: { base: "#101010", sidebar: "#141414", dock: "#161616", card: "#1A1A1A", cardHover: "#222222",
                    elevated: "#242424", input: "#1C1C1C", tag: "#222222", selected: "#262626",
                    silver: "#C4C4C0", silverDim: "#918E88", text: "#F5F0EC", textStrong: "#FFFFFF", textSecondary: "#A8A49E",
                    line: "#FFFFFF", capTop: "#1C1C1C", capBottom: "#000000", capBorder: "#393939", capBorderHover: "#6E6E6E",
                    menuTop: "#1E1E1E", menuBottom: "#161616" },
            light: { base: "#F1EBE2", sidebar: "#E8E0D4", dock: "#FAF6F0", card: "#FBF8F3", cardHover: "#ECE4D8",
                     elevated: "#FFFFFF", input: "#FCFAF6", tag: "#E3DACD", selected: "#E0D6C8",
                     silver: "#3F3A34", silverDim: "#4F4841", text: "#1A1612", textStrong: "#0A0806", textSecondary: "#3B352F",
                     line: "#000000", capTop: "#FFFFFF", capBottom: "#E0D6C8", capBorder: "#C9BEAF", capBorderHover: "#958A7D",
                     menuTop: "#FFFFFF", menuBottom: "#F6F1EA" }
        }
        return themes[shownTheme] || themes.black
    }
    readonly property color surfaceBase: themeColors.base
    readonly property color surfaceDeep: themeColors.base
    readonly property color surfaceSidebar: themeColors.sidebar
    readonly property color surfaceDock: themeColors.dock
    readonly property color surfaceCard: themeColors.card
    readonly property color surfaceCardHover: themeColors.cardHover
    readonly property color surfaceElevated: themeColors.elevated
    readonly property color surfaceInput: themeColors.input
    readonly property color surfaceTag: themeColors.tag
    readonly property color surfaceSelected: themeColors.selected
    readonly property color silver: themeColors.silver
    readonly property color silverDim: themeColors.silverDim
    readonly property color textPrimary: themeColors.text
    readonly property color jellyfinColor: "#00A4DC"
    readonly property color subsonicColor: "#FF8500"
    readonly property color textStrong: themeColors.textStrong
    readonly property color textSecondary: themeColors.textSecondary
    readonly property color danger: "#FF6B6B"
    readonly property color success: "#34D399"
    readonly property color windowCloseHover: "#E53935"
    readonly property color borderSubtle: Qt.alpha(themeColors.line, lightTheme ? 0.1 : 0.05)
    readonly property color borderVariant: Qt.alpha(themeColors.line, lightTheme ? 0.16 : 0.09)
    readonly property color borderCard: borderVariant
    readonly property color capTop: themeColors.capTop
    readonly property color capBottom: themeColors.capBottom
    readonly property color capBorder: themeColors.capBorder
    readonly property color capBorderHover: themeColors.capBorderHover
    readonly property color menuTop: themeColors.menuTop
    readonly property color menuBottom: themeColors.menuBottom

    property string appFont: ""
    property int exitCode: 0
    // Read once; the size is set at startup.
    readonly property int openedInterfaceSize: appSettings.value("ui/scale", 0)
    property string lyricsFont: ""
    property bool libraryLyricsEnabled: false
    property int lyricsFontWeight: Font.Bold
    readonly property var fontFamilies: Qt.fontFamilies().filter(family => !family.startsWith("@"))
    readonly property string displayFont: appFont || ((typeof displayFontFamily !== "undefined" && displayFontFamily.length > 0) ? displayFontFamily : "Space Grotesk")
    readonly property string bodyFont: appFont || ((typeof bodyFontFamily !== "undefined" && bodyFontFamily.length > 0) ? bodyFontFamily : "IBM Plex Sans")
    readonly property string monoFont: (typeof monoFontFamily !== "undefined" && monoFontFamily.length > 0) ? monoFontFamily : "IBM Plex Mono"

    property bool settingsInitialized: false
    property int libraryRevision: 0
    property int coversLoading: 0
    property bool appQuitting: false
    property string page: "home"
    property var homeRewind: null
    property string rewindAsked: ""

    // The app can be open across days, so this reruns on window return and at midnight.
    function offerRewind() {
        const now = new Date()
        if (onThisDayDate.toDateString() !== now.toDateString())
            refreshOnThisDay()
        rewindMidnight.interval = new Date(now.getFullYear(), now.getMonth(), now.getDate() + 1) - now + 1000
        rewindMidnight.restart()
        const due = RecordPeriods.dueRewind(now)
        rewindAsked = due ? due.year + "-" + due.month : ""
        if (!due || appSettings.value("rewind/homeDismissed", "") === rewindAsked)
            homeRewind = null
        else
            library.loadRewindOffer(due.year, due.month)
    }
    onActiveChanged: if (active) {
        library.checkMissingFolders()
        pairingNotices = 0
        offerRewind()
        offerDiscordInvite()
    }

    // Nothing announces a drive that comes back.
    Timer {
        interval: 5000
        repeat: true
        running: library.missingFolders.length > 0
        onTriggered: library.checkMissingFolders()
    }

    Timer {
        id: rewindMidnight
        onTriggered: window.offerRewind()
    }

    function dismissHomeRewind() {
        appSettings.setValue("rewind/homeDismissed", homeRewind.year + "-" + homeRewind.month)
        homeRewind = null
    }

    Connections {
        target: library
        // Dismissed while loading stays dismissed.
        function onRewindOfferLoaded(recap) {
            const key = recap.year + "-" + recap.month
            if (key !== window.rewindAsked) return
            const dismissed = appSettings.value("rewind/homeDismissed", "") === key
            window.homeRewind = !dismissed && recap.plays > 0 && recap.listenedMs >= 60 * 60000 ? recap : null
        }
        function onListensChanged() {
            downloadSync.restart()
            refreshOnThisDay()
            if (!window.homeRewind) window.offerRewind()
        }
    }

    // Catches up once the new page is built and most covers loaded, so pages never appear half-built.
    property string shownPage: ""
    readonly property var pageLoader: ({ home: homePageLoader, library: libraryPageLoader, search: searchPageLoader,
                                         radio: radioPageLoader, jellyfin: jellyfinPageLoader, subsonic: subsonicPageLoader,
                                         stats: listeningRecordPageLoader, settings: settingsLoader })[page] || null
    readonly property bool pageBuilt: pageLoader !== null && pageLoader.status === Loader.Ready
    onPageBuiltChanged: settlePage()
    onShownPageChanged: if (shownPage === "search" && searchPageLoader.focusOnShow) {
        searchPageLoader.focusOnShow = false
        focusSearchInput()
    }

    function settlePage() {
        if (pageBuilt && page !== shownPage) {
            pageSettleTimer.ticks = 0
            pageSettleTimer.restart()
        } else {
            pageSettleTimer.stop()
        }
    }

    Timer {
        id: pageSettleTimer
        interval: 50
        repeat: true
        property int ticks: 0
        // Rows and covers are made just after the page, so wait a few ticks; slow covers stop holding it after a second.
        onTriggered: {
            ticks++
            // Pages that read in the background wait, then show their own loading view.
            if (window.pageLoader.item && window.pageLoader.item.recordReady === false && ticks < 24)
                return
            if ((ticks >= 3 && window.coversLoading === 0) || ticks >= 24) {
                stop()
                window.shownPage = window.page
            }
        }
    }
    property real homeScrollPosition: 0
    property var libraryScrollPositions: ({})
    property string libraryTab: "songs"
    property string libraryViewMode: "grid"
    property string songFilterMode: "ALL"
    property string songSortMetric: "title"
    property bool songSortAscending: true
    property string artistSortMetric: "name"
    property bool artistSortAscending: true
    property string albumSortMetric: "album"
    property bool albumSortAscending: true
    property string genreSortMetric: "count"
    property bool genreSortAscending: false
    property string folderSortMetric: "name"
    property bool folderSortAscending: true
    property bool refineSheetOpen: false
    property string libSearchQuery: ""
    property string searchQuery: ""
    property string activeFormatFilter: "ALL"
    property bool nowPlayingOpen: false
    property bool catalogDetailOpen: false
    property string catalogDetailMode: "artist"
    property string catalogDetailTitle: ""
    // Differs from the title for playlists, keyed by id.
    property string catalogDetailKey: ""
    property var catalogDetailTracks: []
    property var catalogDetailHeroTrack: ({})
    property var catalogDetailHistory: []
    property string nowPlayingMode: "controls" // "controls", "lyrics", "queue"
    // In the tray, pages and Now Playing are dropped and rebuilt on return.
    readonly property bool inTray: !window.visible
    // Pages are dropped behind the mini player too, and come back when the window does.
    readonly property bool pagesAway: inTray || (miniPlayerMode && visibility === Window.Minimized)
    property bool sidebarCollapsed: false
    property var favoriteTracks: ({})
    property var playlists: []
    property string playlistStatus: ""
    property var statusUndo: null
    property string statusUndoText: ""
    onPlaylistStatusChanged: if (playlistStatus) statusTimer.restart()

    // Cleared once hidden, so the same message again counts as a change.
    function clearStatus() {
        playlistStatus = ""
        statusUndo = null
        statusUndoText = ""
    }

    function showUndoable(message, undo) {
        clearStatus()
        statusUndo = undo
        statusUndoText = message
        playlistStatus = message
    }

    // Playlist saves end on their own time, so a result waits while Undo or another result is showing.
    property var waitingSaveResults: []
    property string shownSaveResult: ""
    function showSaveResult() {
        if (waitingSaveResults.length === 0 || statusToast.undoable || (playlistStatus && playlistStatus === shownSaveResult)) return
        clearStatus()
        shownSaveResult = waitingSaveResults.shift()
        playlistStatus = shownSaveResult
    }
    property var playlistPendingExport: null
    property var playCounts: ({})
    property var seenAt: ({})
    property int repeatMode: 0 // 0: Off, 1: Repeat All, 2: Repeat One
    property var playbackQueue: []
    property var originalPlaybackQueue: []
    property var radioPlaybackQueue: []
    property var originalRadioPlaybackQueue: []
    property bool playbackQueueRestored: false
    property var playbackHistory: []
    property var selectedTrackPaths: ({})
    property bool playbackHistoryRestored: false
    property var historyTrackedTrack: null
    property double historyAccumulatedMs: 0
    property double historyPlayingSince: 0
    property double historyStartedAt: 0
    property int openDialogs: 0
    property bool historyRecordedForTrack: false
    property bool historyScrobbledForTrack: false
    property var lastHandledTrack: null
    property bool songNoticeDue: false
    property string noticeAwaitingCover: ""
    property int queueRevision: 0
    property bool playbackPending: false
    readonly property bool playerVisuallyPlaying: player.isPlaying || playbackPending
    readonly property var phonePlayback: phoneRemote.phonePlayback
    // So a paused phone or a gap between songs here never takes over the dock.
    property bool phoneOwnsDock: false
    readonly property bool phoneInDock: phoneOwnsDock && phonePlayback.title !== undefined && !playerVisuallyPlaying

    function updatePhoneOwnership() {
        if (playerVisuallyPlaying || phonePlayback.title === undefined)
            phoneOwnsDock = false
        else if (phonePlayback.isPlaying)
            phoneOwnsDock = true
    }
    onPlayerVisuallyPlayingChanged: updatePhoneOwnership()
    onPhonePlaybackChanged: updatePhoneOwnership()

    function shownPrevious() {
        if (phoneInDock) phoneRemote.sendToPhone("previous")
        else playPrevious()
    }
    function shownNext() {
        if (phoneInDock) phoneRemote.sendToPhone("next")
        else playNext()
    }
    function setShownVolume(value) {
        if (phoneInDock) phonePlayer.setVolume(value)
        else setPlayerVolume(value)
    }
    property double phoneClock: Date.now()
    readonly property int phonePositionMs: phoneInDock
        ? Math.min(phonePlayback.durationMs, phonePlayback.positionMs + (phonePlayback.isPlaying ? Math.max(0, phoneClock - phonePlayback.updatedAt) : 0))
        : 0

    QtObject {
        id: phonePlayer
        readonly property var currentTrack: ({
            title: phonePlayback.title,
            artist: phonePlayback.artist,
            artworkUrl: phonePlayback.artwork,
            filePath: phonePlayback.filePath
        })
        readonly property int position: phonePositionMs
        readonly property int duration: phonePlayback.durationMs || 0
        readonly property real volume: Math.max(0, phonePlayback.volumePercent) / 100
        readonly property bool shuffleEnabled: false
        readonly property var audioFormat: ({})
        readonly property bool isPlaying: !!phonePlayback.isPlaying
        readonly property var waveform: []
        function seek(positionMs) { phoneRemote.sendToPhone("seek:" + Math.round(positionMs)) }
        function togglePlay() { phoneRemote.sendToPhone(phonePlayback.isPlaying ? "pause" : "play") }
        function setVolume(value) { phoneRemote.sendToPhone("volume:" + Math.round(value * 100)) }
    }
    readonly property var shownPlayer: phoneInDock ? phonePlayer : player
    readonly property bool shownPlaying: phoneInDock ? !!phonePlayback.isPlaying : playerVisuallyPlaying
    onPhoneInDockChanged: if (phoneInDock && nowPlayingMode !== "controls") nowPlayingMode = "controls"

    Timer {
        interval: 500
        repeat: true
        running: phoneInDock && phonePlayback.isPlaying
        triggeredOnStart: true
        onTriggered: phoneClock = Date.now()
    }

    property var miniPlayerWindow: miniPlayerLoader.item
    readonly property bool miniPlayerMode: miniPlayerWindow ? miniPlayerWindow.visible : false
    property bool miniPlayerAlwaysOnTop: true
    property bool closeToTray: true
    property bool startMinimizedToTray: false
    property string nowPlayingNotifications: "minimized"
    property bool resumeQueueOnLaunch: true
    // Long tracks, like mixes and audiobooks, resume where left.
    property var resumePositions: ({})
    readonly property int longTrackMs: 20 * 60000
    // Set while a track starts at a given place, as on launch or from another device.
    property bool startsAtGivenPosition: false
    property bool globalShortcutsEnabled: false
    readonly property bool globalShortcutsSupported: globalShortcuts.supported
    readonly property string globalShortcutStatus: globalShortcuts.status
    readonly property var globalShortcutBindings: globalShortcuts.shortcuts
    property var inAppShortcutBindings: ({})
    property string inAppShortcutStatus: ""
    property bool inAppShortcutRefused: false
    property bool accessHintsVisible: false
    property int lyricsFontSize: 28
    property string defaultLaunchPage: "last"
    // Library can't be hidden: it's the fallback. Settings is pinned at the bottom.
    readonly property var sidebarPages: ["home", "library", "jellyfin", "subsonic", "radio", "search", "stats"]
    property var sidebarOrder: sidebarPages
    property var sidebarHidden: []
    readonly property var visibleSidebarPages: sidebarOrder.filter(page => !sidebarHidden.includes(page))

    function sidebarPageLabel(page) {
        switch (page) {
        case "home": return qsTr("Home")
        case "library": return qsTr("Library")
        case "jellyfin": return "Jellyfin"
        case "subsonic": return "Subsonic"
        case "radio": return qsTr("Radio")
        case "search": return qsTr("Search")
        case "stats": return qsTr("Listening Record")
        }
        return page
    }

    function sidebarPageIcon(page) {
        return ({ home: "house", library: "music", stats: "clock" })[page] || page
    }

    function setSidebarPages(order, hidden) {
        if (!Array.isArray(order)) order = []
        if (!Array.isArray(hidden)) hidden = []
        sidebarOrder = order.filter((page, index) => sidebarPages.includes(page) && order.indexOf(page) === index)
            .concat(sidebarPages.filter(page => !order.includes(page)))
        sidebarHidden = hidden.filter(page => page !== "library" && sidebarPages.includes(page))
    }
    property string settingsSection: "library"
    property var excludedFolders: []
    property bool ignoreShortClips: false
    property int shortClipSeconds: 30
    property string trackDensity: "comfortable"
    property bool showFormatBadges: true
    property int albumArtRadius: 16
    property string nowPlayingBackdrop: "tinted"
    property string nowPlayingVisualizer: "off"
    property var downloadRules: validDownloadRules({})
    property bool matchPhoneLook: false
    property string seekBarStyle: "line"
    property bool floatingPlayerBar: false
    property bool playerBarGlass: false
    property string playerBarBlur: "medium"
    function supportedBlur(value) { return ["clear", "light", "medium", "strong"].includes(value) ? value : "medium" }
    // Detail pages run behind the title bar, which stays clear until scrolled.
    readonly property real catalogTopInset: catalogDetailLoader.item ? customTitleBar.height : 0
    readonly property bool titleBarClear: catalogDetailOpen && catalogTopInset > 0 && !catalogDetailLoader.item.headingScrolledAway
    readonly property color titleBarIcon: titleBarClear && catalogDetailLoader.item.photoHeader ? "#C4C4C0" : silverDim
    readonly property real pageBottomInset: floatingPlayerBar ? miniPlayerDock.height + 2 * miniPlayerDock.floatMargin : 0
    property bool showRemainingTime: true
    property string sleepTimerMode: "off"
    property string sleepTimerStatus: qsTr("Off")
    property bool sleepFadeOut: true
    property int sleepTimerRemainingSeconds: 0
    property bool autoplayEnabled: false
    property bool autoplayEverySource: false
    property int crossfadeSeconds: 0
    property bool volumeLimitEnabled: false
    property int maxVolumePercent: 80
    property string replayGainMode: "off"
    property bool preferLocalLyrics: true
    property bool embedCoversInFiles: true
    property string settingsSearchQuery: ""
    property string lyricsAlignment: "left"
    property string lyricsActiveStyle: "white"
    property bool offlineBlackout: false
    property bool svcLrclib: true
    property bool svcRadio: true
    property bool svcDeezer: true
    property bool svcItunes: true
    property bool svcAudiodb: true
    property bool svcWiki: true
    property bool svcArchive: true
    property bool svcDiscord: false
    readonly property var defaultHomeSections: ["startHere", "heavyRotation", "recentlyPlayed", "onThisDay",
        "recentlyAdded", "forgottenFavorites", "albums", "artists"].map(id => ({ id: id, shown: true }))
    property var homeSections: defaultHomeSections
    readonly property var defaultPlayerBarButtons: ["phone", "speakers", "lyrics", "queue", "miniPlayer", "nowPlaying"]
        .map(id => ({ id: id, shown: true }))
    property var playerBarButtons: defaultPlayerBarButtons
    property bool svcPhoneRemote: false
    // Server unlikes no server list has shown taken yet, by normalised path.
    property var unsentServerUnlikes: ({})
    // Auto Backup belongs to this computer, so backups don't carry it and restoring one leaves it as it is.
    property string autoBackupMode: "off"
    property int autoBackupDays: 3
    property string autoBackupFolder: ""
    property real autoBackupLastAt: 0
    property string autoBackupProblem: ""
    // A newly chosen folder gets a backup soon, rather than when the next one is due.
    property bool autoBackupFolderNew: false
    property bool scrobbleListenBrainzEnabled: false
    property string scrobbleListenBrainzUser: ""
    property bool scrobbleListenBrainzConnected: false
    property bool scrobbleLibreFmEnabled: false
    property string scrobbleLibreFmUser: ""
    property bool scrobbleLibreFmConnected: false
    property bool scrobbleLastFmEnabled: false
    property string scrobbleLastFmUser: ""
    property bool scrobbleLastFmConnected: false
    property bool lastTrackRestored: false
    property bool playerStateDirty: false
    property bool jellyfinConnecting: false
    property string jellyfinError: ""
    readonly property bool jellyfinSignedIn: streaming.jellyfinConnected
    onJellyfinSignedInChanged: if (jellyfinSignedIn) jellyfinError = ""
    property bool subsonicConnecting: false
    property string subsonicError: ""
    readonly property bool subsonicSignedIn: streaming.subsonicConnected
    onSubsonicSignedInChanged: if (subsonicSignedIn) subsonicError = ""

    ShortcutDefinitions {
        id: shortcutDefinitions
    }

    Binding {
        target: discord
        property: "enabled"
        value: settingsInitialized && svcDiscord && !offlineBlackout
    }

    Binding {
        target: player
        property: "crossfadeMs"
        value: crossfadeSeconds * 1000
    }

    Binding {
        target: phoneRemote
        property: "queueRevision"
        value: queueRevision
    }

    Binding {
        target: phoneRemote
        property: "lookSyncEnabled"
        value: matchPhoneLook
    }

    Connections {
        target: phoneRemote
        function onLookChanged() {
            const look = phoneRemote.look
            appTheme = look.theme
            accentName = look.accent
            customAccentColor = look.customColor
            saveSetting("phone/lookChangedAt", look.changedAt)
        }
        // Saved straight away, as favourites loading at launch can change it before settings finish.
        function onLikedServerKeysChanged() {
            appSettings.setValue("services/phoneRemoteServerLikes", phoneRemote.likedServerKeys)
        }
    }

    Binding {
        target: phoneRemote
        property: "enabled"
        value: settingsInitialized && svcPhoneRemote && !offlineBlackout
    }

    Binding {
        target: player
        property: "spectrumEnabled"
        value: nowPlayingVisualizer !== "off" && nowPlayingOpen && nowPlayingMode === "controls" && !phoneInDock && speakers.activeId === ""
            && window.visible && window.visibility !== Window.Minimized
    }

    Binding {
        target: player
        property: "audioMeterEnabled"
        value: (nowPlayingLoader.item !== null && nowPlayingLoader.item.audioMeterVisible)
            || (miniPlayerWindow !== null && miniPlayerWindow.audioMeterVisible)
    }

    Binding {
        target: player
        property: "waveformEnabled"
        value: settingsInitialized && seekBarStyle === "waveform"
    }

    Connections {
        target: streaming
        function onServerConnected(protocol, displayName) {
            if (protocol === "jellyfin") {
                jellyfinConnecting = false
                jellyfinError = ""
            } else if (protocol === "subsonic") {
                subsonicConnecting = false
                subsonicError = ""
            }
        }
        function onServerFailed(protocol, message) {
            if (protocol === "jellyfin") {
                jellyfinConnecting = false
                jellyfinError = message
            } else if (protocol === "subsonic") {
                subsonicConnecting = false
                subsonicError = message
            }
        }
        function onSignInExpired(protocol) {
            playlistStatus = qsTr("Sign in to %1 again").arg(protocol === "jellyfin" ? "Jellyfin" : "Subsonic")
        }
        // Unlikes only go the other way, so an older server copy never undoes a like here.
        function onRemoteTracksChanged() {
            downloadSync.restart()
            phoneRemote.serverTracks = streaming.remoteTracks
            if (!settingsInitialized) return
            const read = LikesSync.readServerLikes(streaming.remoteTracks, unsentServerUnlikes,
                                                   normalizedPlaylistPath, isFavorite, false)
            forgetServerUnlikes(read.taken)
            if (read.like.length === 0) return
            const favs = Object.assign({}, favoriteTracks)
            read.like.forEach(track => favs[normalizedPlaylistPath(track.filePath)] = true)
            favoriteTracks = favs
            read.like.forEach(track => services.loveTrack(track, true))
        }
        function onServerTracksFetched(tracks) {
            if (!settingsInitialized) return
            const read = LikesSync.readServerLikes(tracks, unsentServerUnlikes, normalizedPlaylistPath, isFavorite, true)
            read.resend.forEach(track => streaming.setServerFavorite(track.filePath, false))
            forgetServerUnlikes(read.taken)
        }
        function onServerAccountChanged(protocol) {
            saveUnsentServerUnlikes(LikesSync.withoutProvider(unsentServerUnlikes, protocol))
        }
        function onServerFavoriteFailed(filePath) {
            if (offlineBlackout) return
            clearStatus()
            playlistStatus = qsTr("Couldn't update the like on your server")
        }
        function onRemoteLibraryLoadingChanged() {
            if (streaming.remoteLibraryLoading) {
                if (streaming.jellyfinConnected) jellyfinError = ""
                if (streaming.subsonicConnected) subsonicError = ""
            } else {
                downloadSync.restart()
                restoreLastPlayedTrack()
                restorePlaybackQueue()
                restorePlaybackHistory()
                streaming.checkServerQueue()
            }
        }
        // Server matches replace unplayed picks, unless the queue changed meanwhile.
        function onSoundsAlikeFound(filePath, scores) {
            if (!instantMixSeed || instantMixSeed.filePath !== filePath) return
            instantMixSoundsAlike = scores
            const index = currentQueueIndex(playbackQueue)
            const upcoming = playbackQueue.slice(index + 1)
            if (index < 0 || !upcoming.length || queueRevision !== instantMixQueueRevision || player.shuffleEnabled) return
            const played = playbackQueue.slice(0, index + 1)
            const picks = library.similarTracks([instantMixSeed], played.map(track => track.filePath), [], upcoming.length,
                                                favoriteTracks, played[index], streaming.remoteTracks, scores,
                                                autoplayEverySource)
            const queue = uniqueTracks(played.concat(picks))
            playbackQueue = queue
            originalPlaybackQueue = queue.slice()
            const paths = {}
            queue.forEach(song => paths[song.filePath] = true)
            instantMixPaths = paths
            queueRevision++
        }
        function onServerLyricsFetched(filePath, lyrics, provider) {
            const track = player.currentTrack
            if (!track || track.filePath !== filePath) return
            // Lyrics picked meanwhile are kept.
            if (services.chosenLyrics(track.title || track.fileName || "", track.artist || "", track.album || "").text) return
            if (lyrics && lyrics.trim().length) {
                applyLyrics(lyrics, provider)
            } else if (!offlineBlackout && svcLrclib) {
                services.fetchLyrics(track.title || track.fileName || "", track.artist || "", track.album || "", track.durationSeconds || 0)
            }
        }
    }

    Connections {
        target: library
        function onSimilarTracksFound(tracks) {
            const requestedFor = similarRequestedFor
            similarRequestedFor = ""
            // Picked for a song no longer playing.
            if (requestedFor !== player.currentTrack.filePath) topUpQueue()
            else if (queueRunsLow()) appendAutoplayPicks(tracks)
        }
        // Here, as the Listening Record may have closed during the import.
        function onListeningHistoryImported(added, found, playlists, playlistSongs) {
            // C++ lists arrive as sequences.
            const offered = Array.from(playlists, playlist => ({ name: playlist.name, trackPaths: Array.from(playlist.trackPaths) }))
            if (offered.length > 0) {
                playlistImportOffer.playlists = offered
                playlistImportOffer.listed = playlistSongs
                playlistImportOffer.open()
                // Playlists without plays: the offer says what was found.
                if (found === 0) return
            }
            window.playlistStatus = added < 0 ? qsTr("Couldn't save the imported plays")
                : found === 0 ? qsTr("No listening history found in these files")
                : added === 0 ? qsTr("Everything in these files is already in your record")
                : qsTr("Added %n play(s) to your record", "", added)
        }
        function onSongsMoved(moved) { followMovedSongs(moved) }
        function onTracksChanged() {
            libraryRevision++
            refreshLibraryState()
            reconcileTrackSnapshots()
            reconcileLibraryMaps()
            libraryLyricsTimer.restart()
        }
    }

    Timer {
        id: libraryLyricsTimer
        interval: 3000
        onTriggered: {
            if (window.libraryLyricsEnabled && window.svcLrclib && !window.offlineBlackout)
                services.fetchLibraryLyrics(library.playbackTracks())
            else
                services.stopLibraryLyrics()
        }
    }

    property var parsedLyrics: parseLrc(player.currentLyrics)
    property int activeLyricIndex: -1
    property var lyricDisplayItems: buildLyricDisplayItems(parsedLyrics)
    property int activeLyricDisplayIndex: -1
    property string lyricsProvider: ""
    property int lyricsSyncOffsetMs: 0
    property bool lyricSearchOpen: false
    property bool lyricSearchLoading: false
    property var lyricSearchResults: []
    property var lyricsSelectionCallback: null
    property string lyricSearchQuery: ""
    property bool lyricCustomEditorOpen: false
    property string lyricCustomText: ""

    function trackIdentity(track) {
        if (!track) return ""
        const title = String(track.title || track.fileName || "").trim().toLowerCase()
        const artist = String(track.artist || "").trim().toLowerCase()
        const album = String(track.album || "").trim().toLowerCase()
        return title ? title + "\u001f" + artist + "\u001f" + album : String(track.filePath || "")
    }

    function uniqueTracks(source) {
        const seen = Object.create(null)
        return (source || []).filter(track => {
            const key = trackIdentity(track)
            if (!key || seen[key]) return false
            seen[key] = true
            return true
        })
    }

    function isServerPath(filePath) {
        return filePath.startsWith("subsonic:") || filePath.startsWith("jellyfin:")
    }

    function availableTracks() {
        return library.playbackTracks()
    }

    function playbackTracks() {
        return availableTracks().concat(streaming.remoteTracks || [])
    }

    // Aligned with paths, undefined where no track matches.
    function tracksForPaths(paths) {
        const remoteByPath = {}
        const remoteTracks = streaming.remoteTracks || []
        remoteTracks.forEach(track => remoteByPath[normalizedPlaylistPath(track.filePath)] = track)
        return library.tracksForPaths(paths).map((track, index) =>
            track.filePath ? track : remoteByPath[normalizedPlaylistPath(paths[index])])
    }

    function updateVisibleLibrary() {
        if (page === "search") {
            library.setSearchFilter(searchQuery, activeFormatFilter, excludedFolders, ignoreShortClips ? shortClipSeconds : 0)
        } else {
            library.setLibraryFilter(libSearchQuery, songFilterMode, favoriteTracks,
                                     songFilterMode === "RECENTLY_ADDED" ? "newest" : songSortMetric,
                                     songSortAscending, excludedFolders, ignoreShortClips ? shortClipSeconds : 0)
        }
    }

    // Built once while closed, so opening doesn't build them in that frame.
    property bool queueRowsPrimed: false
    readonly property bool queueEntriesNeeded: (nowPlayingMode === "queue"
            && (nowPlayingOpen || (!queueRowsPrimed && nowPlayingLoader.status === Loader.Ready)))
        || (miniPlayerWindow && miniPlayerWindow.visible && miniPlayerWindow.mode === "queue")
    readonly property var queueEntries: queueEntriesNeeded ? buildQueueEntries() : []

    // The list shows the songs coming up soon and adds more as it's scrolled, so a long queue opens as fast as a short one.
    readonly property int queuePageSize: 60
    property int queueRowsShown: queuePageSize

    function showMoreQueue() {
        if (queueRowsShown < activePlaybackQueue().length) queueRowsShown += queuePageSize
    }

    function buildQueueEntries() {
        queueRevision
        const entries = []
        if (playbackHistory.length) {
            entries.push({ type: "header", title: qsTr("HISTORY") })
            playbackHistory.slice().reverse().forEach(track => entries.push({ type: "track", track: track, title: track.title, fileName: track.fileName, filePath: track.filePath, artist: track.artist, album: track.album, duration: track.duration }))
        }
        if (player.currentTrack && player.currentTrack.filePath) {
            entries.push({ type: "header", title: qsTr("NOW PLAYING"), current: true })
            entries.push({ type: "current", track: player.currentTrack, title: player.currentTrack.title, fileName: player.currentTrack.fileName, filePath: player.currentTrack.filePath, artist: player.currentTrack.artist, album: player.currentTrack.album, duration: player.currentTrack.duration })
        }
        const idle = !playbackQueue.length && !(player.currentTrack && player.currentTrack.filePath)
        const queue = idle ? [] : activePlaybackQueue()
        const currentIndex = currentQueueIndex(queue)
        const upcoming = currentIndex >= 0 ? queue.slice(currentIndex + 1) : queue
        if (upcoming.length) {
            entries.push({ type: "header", title: instantMixSeed
                ? qsTr("INSTANT MIX FROM %1").arg((instantMixSeed.title || instantMixSeed.fileName || "").toUpperCase())
                : qsTr("UP NEXT") })
            const baseOffset = currentIndex >= 0 ? currentIndex + 1 : 0
            upcoming.slice(0, queueRowsShown).forEach((track, idx) => entries.push({
                type: "track",
                track: track,
                title: track.title,
                fileName: track.fileName,
                filePath: track.filePath,
                artist: track.artist,
                album: track.album,
                duration: track.duration,
                partyGuest: track.partyGuest || "",
                queueEditable: true,
                queueIndex: baseOffset + idx
            }))
        }
        return entries
    }

    property var radioStations: []
    property var radioFavoriteStations: []
    property var radioRecentStations: []
    property var radioCustomStations: []
    property string radioSearchQuery: ""
    property var serverSearchQueries: ({})
    property string radioActiveTag: "ALL"
    property string radioCountryFilter: ""
    property string radioLanguageFilter: ""
    property string radioSortOrder: "votes"
    property bool radioSortDescending: true
    property string radioViewMode: "grid"
    property bool radioRefineOpen: false
    property bool radioLoading: false
    property bool radioFailed: false
    readonly property bool radioIsCustomized: radioActiveTag !== "ALL" || radioCountryFilter.length > 0 || radioLanguageFilter.length > 0 || radioSortOrder !== "votes" || !radioSortDescending

    Connections {
        target: services
        function onLyricsFetched(title, artist, lyrics, provider) {
            if (player.currentTrack) {
                const curTitle = player.currentTrack.title || player.currentTrack.fileName || ""
                if (curTitle.toLowerCase() === title.toLowerCase() && (player.currentTrack.artist || "").toLowerCase() === artist.toLowerCase()) {
                    applyLyrics(lyrics, provider)
                }
            }
        }
        function onLyricsSearchResultsReady(results) {
            lyricSearchLoading = false
            lyricSearchResults = results || []
        }
        function onRadioStationsLoaded(stations, failed) {
            radioLoading = false
            radioFailed = failed
            radioStations = stations
        }
        function onListenBrainzPlaylistSaved(message) {
            waitingSaveResults.push(message)
            showSaveResult()
        }
        function onListenBrainzValidationFinished(valid, userName, error) {
            if (valid) {
                window.scrobbleListenBrainzUser = userName
                window.scrobbleListenBrainzConnected = true
                window.scrobbleListenBrainzEnabled = true
                appSettings.setValue("scrobble/listenbrainz_user", userName)
                appSettings.setValue("scrobble/listenbrainz_enabled", true)
                likesSync.restart()
            }
        }
        function onScrobbleAccountAuthFinished(service, success, userName, error) {
            if (!success)
                return
            if (service === "lastfm") {
                window.scrobbleLastFmUser = userName
                window.scrobbleLastFmConnected = true
                window.scrobbleLastFmEnabled = true
            } else {
                window.scrobbleLibreFmUser = userName
                window.scrobbleLibreFmConnected = true
                window.scrobbleLibreFmEnabled = true
            }
            appSettings.setValue("scrobble/" + service + "_user", userName)
            appSettings.setValue("scrobble/" + service + "_enabled", true)
            likesSync.restart()
        }
        function onLovesHoldEnded() {
            likesSync.restart()
        }
        function onCoverApplied(album, artist, artworkPath, filePath) {
            library.setAlbumArtwork(album, artist, artworkPath)
            if (filePath) {
                library.setCustomArtwork(filePath, artworkPath)
            }
            if (player.currentTrack) {
                const trackAlbum = player.currentTrack.album || ""
                const trackArtist = player.currentTrack.artist || ""
                const trackFile = player.currentTrack.filePath || ""
                const sameArtist = !artist || trackArtist.trim().toLowerCase() === artist.trim().toLowerCase()
                if ((filePath && trackFile === filePath) || (album && sameArtist && trackAlbum.trim().toLowerCase() === album.trim().toLowerCase())) {
                    player.updateCurrentTrackArtwork(artworkPath)
                }
            }
        }
        function onUpdateCheckFinished(updateAvailable, latestVersion, releaseUrl, releaseNotes, manual) {
            updateChecking = false
            updateAvailableState = updateAvailable
            updateUrl = releaseUrl
            updateReady = false
            updateDownloadFailed = false
            if (updateAvailable) {
                updateStatusText = qsTr("Update available: v%1").arg(latestVersion)
                if (services.canInstallUpdates() && (manual || appSettings.value("updates/automatic", true)))
                    startUpdateDownload()
                else if (!manual && appSettings.value("updates/promptedVersion", "") !== latestVersion)
                    showUpdatePrompt(latestVersion)
            } else {
                updateStatusText = qsTr("CassetteCat is up to date (v%1)").arg(Qt.application.version)
            }
        }
        function onUpdateReady(version) {
            updateReady = true
            updateStatusText = qsTr("v%1 is ready. It installs when you close CassetteCat").arg(version)
            showUpdatePrompt(version)
        }
        function onUpdateDownloadFailed() {
            updateDownloadFailed = true
            updateStatusText = qsTr("The update couldn't be downloaded. You can get it from the release page instead")
        }
        function onUpdateCheckFailed(error, manual) {
            updateChecking = false
            updateStatusText = qsTr("Update check failed: %1").arg(error)
        }
    }

    property string updateStatusText: qsTr("Current version: v%1").arg(Qt.application.version)
    property bool updateChecking: false
    property bool updateAvailableState: false
    property string updateUrl: ""
    property bool updateReady: false
    property bool updateDownloadFailed: false

    function showUpdatePrompt(version) {
        updatePrompt.version = version
        if (!discordInvite.visible)
            updatePrompt.open()
    }

    function startUpdateDownload() {
        updateStatusText = qsTr("Downloading the update...")
        services.downloadUpdate()
    }

    // For computers where it stays open for days.
    Timer {
        interval: 60 * 60 * 1000
        repeat: true
        running: settingsInitialized
        onTriggered: checkForUpdatesOnLaunch()
    }

    function checkForUpdatesOnLaunch() {
        if (installedFromStore) return
        if (Date.now() - Number(appSettings.value("updates/lastCheck", 0)) < 24 * 60 * 60 * 1000) return
        appSettings.setValue("updates/lastCheck", Date.now())
        services.checkForUpdates(false)
    }

    function checkForUpdates() {
        updateChecking = true
        updateStatusText = qsTr("Checking for updates...")
        services.checkForUpdates(true)
    }

    function downloadUpdate() {
        if (updateReady) {
            restartApp()
        } else if (services.canInstallUpdates() && !updateDownloadFailed) {
            startUpdateDownload()
        } else if (updateUrl) {
            services.openExternalUrl(updateUrl)
        }
    }

    // Flickables don't follow focus, so scroll every enclosing one.
    onActiveFocusItemChanged: {
        const item = activeFocusItem
        if (!item || item.mouseFocused) return
        for (let view = item.parent; view; view = view.parent) {
            if (view.flickableDirection === undefined) continue
            const r = item.mapToItem(view.contentItem, 0, 0, item.width, item.height)
            if (view.contentHeight > view.height) {
                const top = Math.min(r.y, Math.max(view.contentY, r.y + r.height - view.height))
                view.contentY = Math.max(view.originY, Math.min(top, view.originY + view.contentHeight - view.height))
            }
            if (view.contentWidth > view.width) {
                const left = Math.min(r.x, Math.max(view.contentX, r.x + r.width - view.width))
                view.contentX = Math.max(view.originX, Math.min(left, view.originX + view.contentWidth - view.width))
            }
        }
    }

    Component.onCompleted: {
        const savedW = appSettings.value("window/width", 1120)
        const savedH = appSettings.value("window/height", 720)
        if (savedW > 400) window.width = Math.min(savedW, Screen.desktopAvailableWidth)
        if (savedH > 300) window.height = Math.min(savedH, Screen.desktopAvailableHeight)

        if (wasMaximized)
            window.showMaximized()

        page = appSettings.value("ui/page", "home")
        homeScrollPosition = appSettings.value("ui/homeScrollPosition", 0)
        window.libraryTab = appSettings.value("ui/libraryTab", "songs")
        libraryViewMode = appSettings.value("ui/libraryViewMode", "grid")
        sidebarCollapsed = appSettings.value("ui/sidebarCollapsed", false)
        libSearchQuery = ""
        searchQuery = ""
        activeFormatFilter = appSettings.value("search/formatFilter", "ALL")
        radioSearchQuery = ""
        radioActiveTag = appSettings.value("radio/activeTag", "ALL")
        radioCountryFilter = appSettings.value("radio/country", "")
        radioLanguageFilter = appSettings.value("radio/language", "")
        radioSortOrder = appSettings.value("radio/sortOrder", "votes")
        radioSortDescending = appSettings.value("radio/sortDescending", true)
        radioViewMode = appSettings.value("radio/viewMode", "grid")
        nowPlayingOpen = false
        nowPlayingMode = appSettings.value("player/nowPlayingMode", "controls")
        miniPlayerAlwaysOnTop = appSettings.value("ui/miniPlayerAlwaysOnTop", true)
        resumeQueueOnLaunch = appSettings.value("player/resumeQueueOnLaunch", true)
        try {
            resumePositions = JSON.parse(appSettings.value("player/resumePositions", "{}"))
        } catch (e) {
            resumePositions = {}
        }
        player.setAudioDevice(appSettings.value("player/audioDeviceId", ""))
        try {
            const savedShortcuts = appSettings.value("ui/inAppShortcuts", "{}")
            const parsedShortcuts = typeof savedShortcuts === "string" ? JSON.parse(savedShortcuts) : savedShortcuts
            inAppShortcutBindings = normalizeInAppShortcutBindings(parsedShortcuts)
        } catch (error) {
            inAppShortcutBindings = ({})
        }
        appSettings.setValue("ui/inAppShortcuts", JSON.stringify(inAppShortcutBindings))
        const defaultGlobalShortcuts = {
            playPause: "Ctrl+Alt+Space",
            previous: "Ctrl+Alt+Left",
            next: "Ctrl+Alt+Right",
            favorite: "Ctrl+Alt+F",
            search: "Ctrl+Alt+S",
            miniPlayer: "Ctrl+Alt+M"
        }
        const savedGlobalShortcuts = {}
        for (const action in defaultGlobalShortcuts)
            savedGlobalShortcuts[action] = appSettings.value("ui/globalShortcut/" + action, defaultGlobalShortcuts[action])
        globalShortcuts.setShortcuts(savedGlobalShortcuts)
        globalShortcutsEnabled = appSettings.value("ui/globalShortcutsEnabled", false)
        closeToTray = appSettings.value("ui/closeToTray", false)
        startMinimizedToTray = appSettings.value("ui/startMinimizedToTray", false)
        nowPlayingNotifications = appSettings.value("ui/nowPlayingNotifications", "minimized")
        if (startMinimizedToTray && tray.available) {
            window.hide()
        }
        lyricsFontSize = appSettings.value("lyrics/fontSize", 28)
        appFont = appSettings.value("ui/font", "")
        lyricsFont = appSettings.value("lyrics/font", "")
        libraryLyricsEnabled = appSettings.value("lyrics/fetchLibrary", false)
        lyricsFontWeight = appSettings.value("lyrics/fontWeight", Font.Bold)
        accentName = appSettings.value("ui/accentName", "recordRed")
        customAccentColor = appSettings.value("ui/customAccentColor", accentPresets[0].base)
        albumArtRadius = appSettings.value("ui/albumArtRadius", 16)
        nowPlayingBackdrop = appSettings.value("player/nowPlayingBackdrop", "tinted")
        nowPlayingVisualizer = visualizerStyle(appSettings.value("player/nowPlayingVisualizer", "off"))
        downloadRules = validDownloadRules(appSettings.value("downloads/rules", ({})))
        matchPhoneLook = appSettings.value("phone/matchLook", false)
        seekBarStyle = appSettings.value("player/seekBarStyle", "line")
        floatingPlayerBar = appSettings.value("ui/floatingPlayerBar", false)
        playerBarGlass = appSettings.value("ui/playerBarGlass", false)
        playerBarBlur = supportedBlur(appSettings.value("ui/playerBarBlur", "medium"))
        appTheme = appSettings.value("ui/appTheme", "black")
        // Saved at once, so a Dark user from before System keeps Dark.
        systemDarkTheme = appSettings.value("ui/systemDarkTheme", appTheme) === "dark" ? "dark" : "black"
        appSettings.setValue("ui/systemDarkTheme", systemDarkTheme)
        showRemainingTime = appSettings.value("player/showRemainingTime", true)
        trackDensity = appSettings.value("ui/trackDensity", "comfortable")
        showFormatBadges = appSettings.value("ui/showFormatBadges", true)
        // Before the switch, as turning it on refilters the library and restores the queue.
        shortClipSeconds = Number(appSettings.value("library/shortClipSeconds", 30))
        ignoreShortClips = appSettings.value("library/ignoreShortClips", false)
        defaultLaunchPage = appSettings.value("ui/defaultLaunchPage", "last")
        try {
            setSidebarPages(JSON.parse(appSettings.value("ui/sidebarOrder", "[]")), JSON.parse(appSettings.value("ui/sidebarHidden", "[]")))
        } catch (e) {
            setSidebarPages([], [])
        }
        settingsSection = appSettings.value("ui/settingsSection", "library")
        try {
            // Up to 1.2.1 it was saved as a list.
            const saved = appSettings.value("library/excludedFolders") || []
            excludedFolders = typeof saved === "string" ? JSON.parse(saved) : Array.from(saved)
        } catch (e) {
            excludedFolders = []
        }
        autoplayEnabled = appSettings.value("player/autoplayEnabled", false)
        autoplayEverySource = appSettings.value("player/autoplayEverySource", false)
        crossfadeSeconds = Number(appSettings.value("player/crossfadeSeconds", 0))
        sleepFadeOut = appSettings.value("player/sleepFadeOut", true)
        volumeLimitEnabled = appSettings.value("player/volumeLimitEnabled", false)
        maxVolumePercent = appSettings.value("player/maxVolumePercent", 80)
        replayGainMode = appSettings.value("player/replayGainMode", "off")
        player.setReplayGainMode(replayGainMode)
        lyricsAlignment = appSettings.value("lyrics/alignment", "left")
        lyricsActiveStyle = appSettings.value("lyrics/activeStyle", "white")
        preferLocalLyrics = appSettings.value("lyrics/preferLocal", true)
        embedCoversInFiles = appSettings.value("covers/embedInFiles", true)
        offlineBlackout = appSettings.value("network/offlineBlackout", false)
        svcLrclib = appSettings.value("services/lrclib", true)
        svcRadio = appSettings.value("services/radio", true)
        svcDeezer = appSettings.value("services/deezer", true)
        svcItunes = appSettings.value("services/itunes", true)
        svcAudiodb = appSettings.value("services/audiodb", true)
        svcWiki = appSettings.value("services/wiki", true)
        svcArchive = appSettings.value("services/archive", true)
        svcDiscord = appSettings.value("services/discord", false)
        homeSections = savedChoices(appSettings.value("home/sections", ""), defaultHomeSections)
        playerBarButtons = savedChoices(appSettings.value("player/barButtons", ""), defaultPlayerBarButtons)
        phoneRemote.loadCodes(appSettings.value("services/phoneRemoteCode", ""), appSettings.value("services/phoneRemotePhones", "[]"))
        svcPhoneRemote = appSettings.value("services/phoneRemote", phoneRemote.usedBefore())
        phoneRemote.pairingNumberSeen = appSettings.value("services/phoneRemoteNumberSeen", false)
        try { unsentServerUnlikes = JSON.parse(appSettings.value("stream/unsentUnlikes", "{}")) || ({}) } catch (e) { unsentServerUnlikes = ({}) }
        // Before favourites load, which forget the songs no longer liked.
        phoneRemote.likedServerKeys = appSettings.value("services/phoneRemoteServerLikes", ({})) || ({})
        // Cached server songs count even when no server answers, which leaves remoteTracksChanged unsent.
        phoneRemote.serverTracks = streaming.remoteTracks
        autoBackupMode = appSettings.value("backup/autoMode", "off")
        autoBackupDays = Number(appSettings.value("backup/autoDays", 3))
        autoBackupFolder = appSettings.value("backup/autoFolder", "")
        autoBackupLastAt = Number(appSettings.value("backup/autoLastAt", 0))
        autoBackupFolderNew = appSettings.value("backup/autoFolderNew", false)
        phoneRemote.allowsUnnumbered = appSettings.value("services/phoneRemoteUnnumbered", phoneRemote.usedBefore())
        // Saved now, as a new install counts as used once its remote was on.
        appSettings.setValue("services/phoneRemoteUnnumbered", phoneRemote.allowsUnnumbered)
        scrobbleListenBrainzEnabled = appSettings.value("scrobble/listenbrainz_enabled", false)
        scrobbleListenBrainzUser = appSettings.value("scrobble/listenbrainz_user", "")
        scrobbleListenBrainzConnected = services.hasListenBrainzSession()
        scrobbleLibreFmEnabled = appSettings.value("scrobble/librefm_enabled", false)
        scrobbleLibreFmUser = appSettings.value("scrobble/librefm_user", "")
        scrobbleLibreFmConnected = services.hasScrobbleSession("librefm")
        scrobbleLastFmEnabled = appSettings.value("scrobble/lastfm_enabled", false)
        scrobbleLastFmUser = appSettings.value("scrobble/lastfm_user", "")
        scrobbleLastFmConnected = services.hasScrobbleSession("lastfm")

        if (defaultLaunchPage && defaultLaunchPage !== "last") {
            page = defaultLaunchPage
        } else {
            page = appSettings.value("ui/page", "home")
        }
        if (sidebarHidden.includes(page))
            page = "library"
        let launchSheet = false
        if (!appSettings.value("ui/setupDone", false) && library.folders.length === 0
                && !streaming.subsonicConnected && !streaming.jellyfinConnected) {
            Qt.callLater(setupSheet.open)
            launchSheet = true
        }
        if (appSettings.value("ui/lastSeenVersion", "") !== Qt.application.version) {
            if ((library.folders.length > 0 || streaming.subsonicConnected || streaming.jellyfinConnected)
                    && whatsNewSheet.notes.length > 0) {
                Qt.callLater(whatsNewSheet.open)
                launchSheet = true
            }
            appSettings.setValue("ui/lastSeenVersion", Qt.application.version)
        }
        // Saved as it opens, so closing before answering doesn't bring it back.
        const firstRunAt = Number(appSettings.value("ui/firstRunAt", Date.now()))
        appSettings.setValue("ui/firstRunAt", firstRunAt)
        discordInviteDue = !launchSheet && discordInviteShown() < discordInviteTimes
            && Date.now() >= Number(appSettings.value("ui/discordInviteNextAt", firstRunAt + discordInviteDelayMs))
        offerDiscordInvite()
        offerRewind()

        songSortMetric = appSettings.value("sort/songMetric", "title")
        songSortAscending = appSettings.value("sort/songAscending", true)
        artistSortMetric = appSettings.value("sort/artistMetric", "name")
        artistSortAscending = appSettings.value("sort/artistAscending", true)
        albumSortMetric = appSettings.value("sort/albumMetric", "album")
        albumSortAscending = appSettings.value("sort/albumAscending", true)
        genreSortMetric = appSettings.value("sort/genreMetric", "count")
        genreSortAscending = appSettings.value("sort/genreAscending", false)
        folderSortMetric = appSettings.value("sort/folderMetric", "name")
        folderSortAscending = appSettings.value("sort/folderAscending", true)
        songFilterMode = appSettings.value("sort/songFilterMode", "ALL")

        repeatMode = appSettings.value("player/repeatMode", 0)
        if (typeof player.setVolume !== "undefined") {
            setPlayerVolume(appSettings.value("player/volume", 1.0))
        }
        if (typeof player.setShuffleEnabled !== "undefined") {
            player.setShuffleEnabled(appSettings.value("player/shuffleEnabled", false))
        }

        try {
            const favStr = appSettings.value("library/favorites", "{}")
            favoriteTracks = JSON.parse(favStr || "{}")
        } catch (e) {
            favoriteTracks = {}
        }
        try {
            radioFavoriteStations = trimmedStations(appSettings.value("radio/favorites", "[]"))
        } catch (e) {
            radioFavoriteStations = []
        }
        try {
            radioRecentStations = trimmedStations(appSettings.value("radio/recents", "[]"))
        } catch (e) {
            radioRecentStations = []
        }
        try {
            radioCustomStations = JSON.parse(appSettings.value("radio/customStations", "[]") || "[]")
        } catch (e) {
            radioCustomStations = []
        }
        restorePlaylists()
        playCounts = numberMapFromData("play-counts", "library/playCounts")
        seenAt = numberMapFromData("seen-at", "library/seenAt")
        phoneRemote.look = { theme: appTheme, accent: accentName, customColor: customAccentColor,
            changedAt: Number(appSettings.value("phone/lookChangedAt", 0)) }
        settingsInitialized = true
        // Moves found while starting came before anything could follow them.
        library.announceMoves()
        services.sendScrobbles()
        likesSync.restart()
        checkForUpdatesOnLaunch()
        reconcileLibraryMaps()
        refreshHomeRecommendations()
        updateVisibleLibrary()

        if (streaming.subsonicConnected || streaming.jellyfinConnected) {
            streaming.refreshLibrary()
        }
        restoreLastPlayedTrack()
        restorePlaybackQueue()
        restorePlaybackHistory()
        if (page === "radio") Qt.callLater(refreshRadio)
        // Without a tray, the window opens as usual.
        if (!startMinimizedToTray || !tray.available) {
            Qt.callLater(function() {
                if (wasMaximized) {
                    window.showMaximized()
                } else {
                    window.showNormal()
                    const savedX = appSettings.value("window/x", -1)
                    const savedY = appSettings.value("window/y", -1)
                    // Monitors left of or above the main one have negative positions.
                    const onScreen = appSettings.value("window/x", "") !== "" && Qt.application.screens.some(screen =>
                        savedX + window.width > screen.virtualX + 100 && savedX < screen.virtualX + screen.width - 100
                        && savedY >= screen.virtualY && savedY < screen.virtualY + screen.height - 100)
                    window.x = onScreen ? savedX : Screen.virtualX + Math.max(0, Math.round((Screen.width - window.width) / 2))
                    window.y = onScreen ? savedY : Screen.virtualY + Math.max(0, Math.round((Screen.height - window.height) / 2))
                }
                window.raise()
                window.requestActivate()
            })
        }
    }

    // Stations saved by older versions kept stray spaces around their names.
    function trimmedStations(saved) {
        return JSON.parse(saved || "[]").map(station => Object.assign({}, station, { name: String(station.name || "").trim() }))
    }

    function restoreLastPlayedTrack() {
        if (!resumeQueueOnLaunch || lastTrackRestored) return
        const lastTrackPath = appSettings.value("player/lastTrack", "")
        if (!lastTrackPath) {
            lastTrackRestored = true
            return
        }
        const track = tracksForPaths([lastTrackPath])[0]
        if (track && track.filePath) {
            lastTrackRestored = true
            startsAtGivenPosition = true
            player.restoreTrack(track, appSettings.value("player/lastPosition", 0))
            startsAtGivenPosition = false
            loadLyricsForTrack(track)
        } else if (!streaming.remoteLibraryLoading && library.trackCount > 0) {
            lastTrackRestored = true
        }
    }

    function persistPlayerState() {
        if (!settingsInitialized || !player.currentTrack || !player.currentTrack.filePath) return
        const values = {
            "player/lastTrack": player.currentTrack.filePath,
            "player/lastPosition": Math.max(0, player.position)
        }
        const path = player.currentTrack.filePath
        const midway = player.position > 60000 && player.position < player.duration - 60000
        if (player.duration > longTrackMs && (midway || resumePositions[path] !== undefined)) {
            const positions = Object.assign({}, resumePositions)
            if (midway) positions[path] = player.position
            else delete positions[path]
            resumePositions = positions
            values["player/resumePositions"] = JSON.stringify(positions)
        }
        appSettings.setValues(values)
    }

    function restorePlaybackHistory() {
        if (playbackHistoryRestored) return
        if (library.trackCount === 0 && streaming.remoteTracks.length === 0) return
        const tracks = restoredTracks("player/history")
        if (tracks.length > 0 || (!streaming.remoteLibraryLoading && library.trackCount > 0)) {
            playbackHistoryRestored = true
            playbackHistory = tracks.slice(0, 50)
        }
    }

    function restorePlaybackQueue() {
        if (!resumeQueueOnLaunch || playbackQueueRestored) return
        if (library.trackCount === 0 && streaming.remoteTracks.length === 0) return
        const queue = restoredTracks("player/queue")
        if (queue.length > 0 || (!streaming.remoteLibraryLoading && library.trackCount > 0)) {
            playbackQueueRestored = true
            playbackQueue = queue
            originalPlaybackQueue = restoredTracks("player/originalQueue")
            if (!originalPlaybackQueue.length) originalPlaybackQueue = playbackQueue.slice()
        }
    }

    function restoredTracks(key) {
        try {
            const savedPaths = JSON.parse(appSettings.value(key, "[]") || "[]")
            return uniqueTracks(tracksForPaths(savedPaths).filter(track => !!track))
        } catch (e) {
            return []
        }
    }

    function savedTrackPaths(trackList) {
        return JSON.stringify((trackList || []).map(track => track.filePath).filter(path => !!path))
    }

    function restorePlaylists() {
        try {
            const saved = JSON.parse(appSettings.value("library/playlists", "[]") || "[]")
            playlists = Array.isArray(saved) ? saved.filter(item => item && item.id && item.name
                                                               && (Array.isArray(item.trackPaths) || Array.isArray(item.rules))) : []
        } catch (e) {
            playlists = []
        }
    }

    function playlistTracks(playlist) {
        if (!playlist) return []
        if (typeof playlist === "string") {
            // Built-in names win over a same-named custom playlist.
            const builtIn = ["Favorites", "Most Played", "Recently Added", "Never Played"].includes(playlist)
            const pl = playlists.find(p => p.id === playlist) || (builtIn ? null : playlists.find(p => p.name === playlist))
            playlist = pl || { name: playlist }
        }
        if (Array.isArray(playlist.rules)) {
            return smartPlaylistTracks(playlist.rules)
        }
        if (Array.isArray(playlist.trackPaths)) {
            return tracksForPaths(playlist.trackPaths).filter(track => !!track)
        }
        if (playlist.name === "Favorites") {
            return availableTracks().filter(track => isFavorite(track.filePath))
        }
        if (playlist.name === "Most Played") {
            return heavyRotation.length > 0 ? heavyRotation : availableTracks().filter(track => (playCounts[track.filePath] || 0) > 0)
        }
        if (playlist.name === "Recently Added") {
            return recentlyAdded
        }
        if (playlist.name === "Never Played") {
            return availableTracks().filter(track => !playCounts[track.filePath])
        }
        return []
    }

    function smartPlaylistTracks(rules) {
        const monthAgo = Date.now() - 30 * 24 * 60 * 60 * 1000
        const decade = start => track => track.year >= start && track.year < start + 10
        const matches = {
            RECENTLY_ADDED: track => (seenAt[track.filePath] || 0) >= monthAgo,
            FAVORITES_ONLY: track => isFavorite(track.filePath),
            MIN_DURATION: track => track.durationSeconds >= 300,
            MAX_DURATION: track => track.durationSeconds > 0 && track.durationSeconds <= 180,
            DECADE_90S: decade(1990),
            DECADE_2000S: decade(2000),
            DECADE_2010S: decade(2010),
            DECADE_2020S: track => track.year >= 2020
        }
        // Unknown rules from newer versions are skipped.
        const known = rules.filter(rule => Object.keys(matches).includes(rule))
        return availableTracks().filter(track => known.every(rule => matches[rule](track))).slice(0, 100)
    }

    function receivePlaylist(name, trackPaths, sentCount) {
        // Smart playlists come from rules, so a phone copy never replaces one.
        const existing = playlists.find(playlist => !playlist.rules && playlist.name.toLowerCase() === name.toLowerCase())
        if (existing && (trackPaths.length || sentCount === 0)) playlists = playlists.map(playlist => playlist === existing ? Object.assign({}, playlist, { trackPaths: trackPaths }) : playlist)
        else if (!existing) playlists = playlists.concat([{ id: Date.now().toString(36) + Math.random().toString(36).slice(2, 6), name: name, trackPaths: trackPaths }])
    }

    function createPlaylist(name, tracks) {
        const title = String(name || "").trim()
        if (!title) return false
        const trackPaths = [...new Set((tracks || []).map(track => track.filePath).filter(path => !!path))]
        playlists = playlists.concat([{ id: Date.now().toString(36), name: title, trackPaths: trackPaths }])
        return true
    }

    function createSmartPlaylist(name, rules) {
        playlists = playlists.concat([{ id: Date.now().toString(36), name: name, rules: rules }])
    }

    function clearListeningRecord() {
        playCounts = {}
        playbackHistory = []
        historyRecordedForTrack = false
        if (library.clearListeningLog()) {
            rewindAsked = ""
            homeRewind = null
        } else {
            playlistStatus = qsTr("Couldn't clear the listening record")
        }
    }

    function isTrackSelected(path) {
        return !!(path && selectedTrackPaths[path])
    }

    function toggleTrackSelection(path) {
        if (!path) return
        const next = Object.assign({}, selectedTrackPaths)
        if (next[path]) delete next[path]
        else next[path] = true
        selectedTrackPaths = next
    }

    function clearTrackSelection() {
        selectedTrackPaths = {}
    }

    function selectedTracks() {
        return playbackTracks().filter(track => isTrackSelected(track.filePath))
    }

    function addSelectedTracksToQueue() {
        appendTracksToQueue(selectedTracks())
        clearTrackSelection()
    }

    function favoriteSelectedTracks() {
        const next = Object.assign({}, favoriteTracks)
        selectedTracks().forEach(track => { if (track.filePath) next[track.filePath] = true })
        favoriteTracks = next
        clearTrackSelection()
    }

    function libraryHealth() {
        const tracks = availableTracks().filter(track => track && track.format !== "STREAM" && !track.remoteId)
        return {
            total: tracks.length,
            // Embedded covers are counted separately in the background.
            withoutCoverFile: tracks.filter(track => !track.artworkUrl).map(track => track.filePath),
            metadataGaps: tracks.filter(track => !track.title || !track.artist || track.artist === "Unknown Artist"
                                                 || !track.album || track.album === "Unknown Album").length,
            duplicateMetadata: LibraryTidy.duplicateGroups(tracks).reduce((total, group) => total + group.length - 1, 0)
        }
    }

    function clearSettingsSearch() {
        settingsSearchBar.collapse()
    }

    function fixTags(songs) {
        libraryTagScan.start(songs)
        clearTrackSelection()
        settingsSection = "health"
        page = "settings"
    }

    property var deletedPlaylist: null
    function deletePlaylist(id) {
        const index = playlists.findIndex(playlist => playlist.id === id)
        if (index < 0) return
        deletedPlaylist = playlists[index]
        playlists = playlists.filter(playlist => playlist.id !== id)
        showUndoable(qsTr("Deleted %1").arg(deletedPlaylist.name), () => {
            if (playlists.some(playlist => playlist.id === id)) return
            const restored = playlists.slice()
            restored.splice(index, 0, deletedPlaylist)
            playlists = restored
        })
    }

    function keepCopiesRecord(keptBy) {
        const paths = Object.keys(keptBy)
        if (paths.length === 0) return
        const likes = Object.assign({}, favoriteTracks)
        paths.filter(isFavorite).forEach(path => {
            delete likes[path]
            delete likes[normalizedPlaylistPath(path)]
            likes[normalizedPlaylistPath(keptBy[path])] = true
        })
        favoriteTracks = likes
        playCounts = LibraryTidy.movedCounts(playCounts, keptBy)
        const placeOf = path => Qt.platform.os === "windows" ? normalizedPlaylistPath(path) : path
        playlists = LibraryTidy.movedInPlaylists(playlists, keptBy, placeOf)
        if (deletedPlaylist) deletedPlaylist = LibraryTidy.movedInPlaylists([deletedPlaylist], keptBy, placeOf)[0]
    }

    // moved is {old path: new path}. It comes after every library change, so only songs still known by an old path
    // are moved, and a later try finishes what an earlier one couldn't.
    function followMovedSongs(moved) {
        if (!settingsInitialized) return
        const placeOf = path => Qt.platform.os === "windows" ? normalizedPlaylistPath(path) : path
        const listed = new Set()
        playlists.forEach(playlist => (playlist.trackPaths || []).forEach(path => listed.add(placeOf(path))))
        const keptBy = {}
        Object.keys(moved).filter(path => isFavorite(path) || playCounts[path] || seenAt[path] || listed.has(placeOf(path)))
            .forEach(path => keptBy[path] = moved[path])
        const paths = Object.keys(keptBy)
        if (paths.length === 0) return
        if (!library.keepDataBeforeMoves()) return
        keepCopiesRecord(keptBy)
        // The earlier date, so a moved song isn't shown as newly added.
        const dates = Object.assign({}, seenAt)
        paths.filter(path => dates[path]).forEach(path => {
            dates[keptBy[path]] = Math.min(dates[keptBy[path]] || dates[path], dates[path])
            delete dates[path]
        })
        seenAt = dates
        playlistStatus = qsTr("Found %n moved song(s)", "", paths.length)
    }

    function playPlaylist(playlist) {
        const tracks = playlistTracks(playlist)
        if (tracks.length) startPlayback(tracks, 0, false)
    }

    function saveQueueAsPlaylist(name) {
        const queue = activePlaybackQueue().filter(track => track.format !== "STREAM")
        return queue.length > 0 && createPlaylist(name, queue)
    }

    function addTrackToPlaylist(id, track) {
        if (!id || !track || !track.filePath || track.format === "STREAM") return false
        let added = false
        playlists = playlists.map(playlist => {
            if (playlist.id !== id || playlist.trackPaths.includes(track.filePath)) return playlist
            added = true
            return Object.assign({}, playlist, { trackPaths: playlist.trackPaths.concat([track.filePath]) })
        })
        if (added) playlistStatus = qsTr("Added to playlist")
        return added
    }

    function appendToQueue(track) {
        return appendTracksToQueue([track])
    }

    function appendTracksToQueue(tracks) {
        const added = addToQueueEnd(tracks, autoplayPicks)
        markChosen(added)
        return added.length > 0
    }

    // Songs moved or added by hand no longer count as autoplay's.
    function markChosen(tracks) {
        const picks = Object.assign({}, autoplayPicks)
        tracks.forEach(track => delete picks[trackIdentity(track)])
        autoplayPicks = picks
    }

    function addToQueueEnd(tracks, picks) {
        const ahead = new Set(playbackQueue.slice(Math.max(0, currentQueueIndex(playbackQueue))).map(trackIdentity))
        const added = queueableTracks(tracks).filter(track => !ahead.has(trackIdentity(track)))
        if (!added.length) return added
        playbackQueue = QueueOrder.withAtEnd(playbackQueue, player.currentTrack, added, picks, trackIdentity)
        originalPlaybackQueue = QueueOrder.withAtEnd(originalPlaybackQueue, player.currentTrack, added, picks, trackIdentity)
        queueRevision++
        return added
    }

    function queueableTracks(tracks) {
        if (player.currentTrack && player.currentTrack.format === "STREAM") return []
        return uniqueTracks(tracks.filter(track => track && track.filePath && track.format !== "STREAM"))
    }

    function insertTrackNext(track) {
        return insertTracksNext([track])
    }

    function insertTracksNext(tracks) {
        const added = queueableTracks(tracks)
        if (!added.length) return false
        if (!playbackQueue.length || !player.currentTrack.filePath) {
            playTrack(added.shift())
            if (!added.length) return true
        }
        // The playing song stays where it is; moving it would lose its queue place.
        const next = added.filter(track => trackIdentity(track) !== trackIdentity(player.currentTrack))
        if (!next.length) return true
        markChosen(next)
        playbackQueue = QueueOrder.withNext(playbackQueue, player.currentTrack, next, trackIdentity)
        originalPlaybackQueue = QueueOrder.withNext(originalPlaybackQueue, player.currentTrack, next, trackIdentity)
        queueRevision++
        return true
    }

    // Library-order playback becomes a queue first, so the remote's index still matches.
    function insertPartySong(track, index, guest) {
        const song = Object.assign({}, track, { partyGuest: guest })
        // Matched as the queue matches, so another copy can't replace the playing song.
        if (player.currentTrack && player.currentTrack.filePath && trackIdentity(player.currentTrack) === trackIdentity(song))
            return false
        const playing = player.currentTrack && player.currentTrack.filePath && player.currentTrack.format !== "STREAM"
        if (playing && !playbackQueue.length) {
            playbackQueue = activePlaybackQueue()
            originalPlaybackQueue = playbackQueue
        }
        // With nothing loaded it waits in the queue rather than starting.
        if (!player.currentTrack || !player.currentTrack.filePath) {
            const others = playbackQueue.filter(candidate => trackIdentity(candidate) !== trackIdentity(song))
            const at = index >= 0 && index <= others.length ? index : others.length
            playbackQueue = others.slice(0, at).concat([song], others.slice(at))
            // The original order can differ from the queue's.
            originalPlaybackQueue = QueueOrder.withGuestSong(originalPlaybackQueue, others.slice(0, at), song, trackIdentity,
                                                             candidate => !!candidate.partyGuest)
            queueRevision++
            return true
        }
        if (!playing || index < 0 || index > playbackQueue.length) return insertTrackNext(song)
        const earlier = playbackQueue.findIndex(candidate => trackIdentity(candidate) === trackIdentity(song))
        const at = earlier >= 0 && earlier < index ? index - 1 : index
        const rest = playbackQueue.filter(candidate => trackIdentity(candidate) !== trackIdentity(song))
        playbackQueue = rest.slice(0, at).concat([song], rest.slice(at))
        originalPlaybackQueue = QueueOrder.withGuestSong(originalPlaybackQueue, rest.slice(0, at), song, trackIdentity,
                                                         candidate => !!candidate.partyGuest, player.currentTrack)
        queueRevision++
        return true
    }

    function openSpeakers() {
        speakersMenu.popup()
    }

    function requestPlaylistImport() {
        playlistImportDialog.open()
    }

    function saveToListenBrainz(playlist) {
        const tracks = playlistTracks(playlist)
        // Set first, as a save that ends at once says why.
        playlistStatus = qsTr("Saving to ListenBrainz…")
        services.saveToListenBrainz(playlist.id, playlist.name, tracks)
    }

    function requestPlaylistExport(playlist) {
        playlistPendingExport = playlist
        playlistExportDialog.open()
    }

    function normalizedPlaylistPath(path) {
        let value = String(path || "").trim()
        if (!value || value.startsWith("#")) return ""
        if (value.startsWith("file://")) value = decodeURIComponent(value.replace(/^file:\/\/\/?/i, ""))
        return value.replace(/\\/g, "/").replace(/^\/+([A-Za-z]:\/)/, "$1").toLowerCase()
    }

    function importM3u(url) {
        const sourcePath = library.localPath(url)
        if (!sourcePath) {
            playlistStatus = qsTr("Could not read playlist")
            return
        }
        const playlist = library.readPlaylist(sourcePath)
        if (!playlist.tracks.length) {
            playlistStatus = qsTr("No playable tracks found in playlist")
            return
        }
        const tracks = tracksForPaths(playlist.tracks.map(track => track.filePath))
            .filter(track => !!track && track.format !== "STREAM")
        if (!tracks.length) {
            playlistStatus = qsTr("No library tracks found in playlist")
            return
        }
        const fileName = sourcePath.replace(/\\/g, "/").split("/").pop()
        const name = fileName.replace(/\.[^.]+$/, "") || qsTr("Imported playlist")
        createPlaylist(name, tracks)
        playlistStatus = qsTr("Imported %1 of %n track(s)", "", playlist.entryCount).arg(tracks.length)
    }

    function exportM3u(url) {
        const playlist = playlistPendingExport
        playlistPendingExport = null
        if (!playlist) return
        const tracks = playlistTracks(playlist)
        const text = "#EXTM3U\n" + tracks.map(track => track.filePath).join("\n") + (tracks.length ? "\n" : "")
        playlistStatus = appSettings.exportTextFile(url, text)
            ? qsTr("Exported %n track(s)", "", tracks.length)
            : qsTr("Could not export playlist")
    }

    function numberMap(value) {
        const result = {}
        if (!value || typeof value !== "object" || Array.isArray(value)) return result
        Object.keys(value).forEach(path => {
            const number = value[path]
            if (typeof number === "number" && isFinite(number) && number > 0) result[path] = number
        })
        return result
    }

    function numberMapFromData(name, legacyKey) {
        try {
            return numberMap(JSON.parse(appSettings.loadData(name, legacyKey) || "{}"))
        } catch (e) {
            return {}
        }
    }

    function sameNumberMap(left, right) {
        const leftKeys = Object.keys(left)
        const rightKeys = Object.keys(right)
        if (leftKeys.length !== rightKeys.length) return false
        return leftKeys.every(path => left[path] === right[path])
    }

    function reconcileLibraryMaps() {
        if (!settingsInitialized || library.trackCount === 0) return
        const nextCounts = Object.assign({}, playCounts)
        const nextSeenAt = Object.assign({}, seenAt)
        const now = Date.now()
        library.availablePaths().forEach(path => {
            if (!nextSeenAt[path]) nextSeenAt[path] = now
        })
        if (!sameNumberMap(playCounts, nextCounts)) playCounts = nextCounts
        if (!sameNumberMap(seenAt, nextSeenAt)) seenAt = nextSeenAt
    }

    function reconcileTrackSnapshots() {
        const snapshotKey = path => String(path || "").replace(/\\/g, "/")
        const snapshots = [].concat(playbackHistory, playbackQueue, originalPlaybackQueue, radioPlaybackQueue,
                                    originalRadioPlaybackQueue, catalogDetailTracks, historyTrackedTrack,
                                    catalogDetailHeroTrack, (catalogDetailHistory || []).map(entry => entry && entry.heroTrack))
        const snapshotPaths = [...new Set(snapshots.filter(track => track && track.filePath)
                                                   .map(track => snapshotKey(track.filePath)))]
        const tracksByPath = {}
        tracksForPaths(snapshotPaths).forEach((track, index) => {
            if (track) tracksByPath[snapshotPaths[index]] = track
        })

        const snapshotChanged = (left, right) => {
            if (!left || !right) return left !== right
            return ["filePath", "title", "fileName", "artist", "album", "genre", "artworkUrl",
                    "duration", "durationSeconds", "format", "source", "remoteId", "lyrics"]
                .some(key => left[key] !== right[key])
        }
        const refreshTrack = track => {
            if (!track || !track.filePath) return track
            const replacement = tracksByPath[snapshotKey(track.filePath)]
            if (!replacement || !snapshotChanged(track, replacement)) return track
            // The guest belongs to the queue entry, not the library.
            return track.partyGuest ? Object.assign({}, replacement, { partyGuest: track.partyGuest }) : replacement
        }

        let changed = false
        const refreshList = list => {
            const source = list || []
            let listChanged = false
            const next = source.map(track => {
                const refreshed = refreshTrack(track)
                if (refreshed !== track) listChanged = true
                return refreshed
            })
            if (listChanged) changed = true
            return listChanged ? next : source
        }

        playbackHistory = refreshList(playbackHistory)
        playbackQueue = refreshList(playbackQueue)
        originalPlaybackQueue = refreshList(originalPlaybackQueue)
        radioPlaybackQueue = refreshList(radioPlaybackQueue)
        originalRadioPlaybackQueue = refreshList(originalRadioPlaybackQueue)
        if (catalogDetailOpen) {
            catalogDetailTracks = filterCatalogDetailTracks(catalogDetailMode, catalogDetailKey, catalogDetailHeroTrack)
            changed = true
        } else {
            catalogDetailTracks = refreshList(catalogDetailTracks)
        }

        const refreshedHistoryTrack = refreshTrack(historyTrackedTrack)
        if (refreshedHistoryTrack !== historyTrackedTrack)
            historyTrackedTrack = refreshedHistoryTrack

        const refreshedHero = refreshTrack(catalogDetailHeroTrack)
        if (refreshedHero !== catalogDetailHeroTrack) {
            catalogDetailHeroTrack = refreshedHero
            changed = true
        }

        let historyChanged = false
        const nextHistory = (catalogDetailHistory || []).map(entry => {
            if (!entry || !entry.heroTrack) return entry
            const heroTrack = refreshTrack(entry.heroTrack)
            if (heroTrack === entry.heroTrack) return entry
            historyChanged = true
            return Object.assign({}, entry, { heroTrack: heroTrack })
        })
        if (historyChanged) {
            catalogDetailHistory = nextHistory
            changed = true
        }
        if (changed) queueRevision++
    }

    function resetHistoryTracking(track) {
        if (historyTrackedTrack) finishHistoryTracking()
        historyTrackedTrack = track && track.filePath ? track : null
        historyAccumulatedMs = 0
        historyPlayingSince = player.isPlaying && historyTrackedTrack ? Date.now() : 0
        historyStartedAt = historyPlayingSince
        historyRecordedForTrack = false
        historyScrobbledForTrack = false
        if (track && track.format !== "STREAM") {
            services.scrobbleNowPlaying(track)
        }
    }

    function pauseHistoryTracking() {
        if (historyPlayingSince > 0) historyAccumulatedMs += Date.now() - historyPlayingSince
        historyPlayingSince = 0
        recordHistoryIfQualified()
    }

    function resumeHistoryTracking() {
        const current = player.currentTrack
        if (!current || !current.filePath) return
        if (!historyTrackedTrack || historyTrackedTrack.filePath !== current.filePath) resetHistoryTracking(current)
        historyPlayingSince = Date.now()
        if (historyStartedAt === 0) historyStartedAt = historyPlayingSince
    }

    // A play at 90%, or 30 s without a length. Scrobbles: half or 4 minutes, as Last.fm and ListenBrainz require.
    function recordHistoryIfQualified() {
        if (!historyTrackedTrack) return
        const durationMs = (historyTrackedTrack.durationSeconds || 0) * 1000 || player.duration
        if (!historyRecordedForTrack && historyAccumulatedMs >= (durationMs > 0 ? durationMs * 0.9 : 30000)) {
            historyRecordedForTrack = true
            const counts = Object.assign({}, playCounts)
            counts[historyTrackedTrack.filePath] = (counts[historyTrackedTrack.filePath] || 0) + 1
            playCounts = counts
            playbackHistory = [historyTrackedTrack].concat(playbackHistory.filter(track => track.filePath !== historyTrackedTrack.filePath)).slice(0, 50)
        }
        if (!historyScrobbledForTrack && historyTrackedTrack.format !== "STREAM" && durationMs > 30000
                && historyAccumulatedMs >= Math.min(durationMs / 2, 240000)) {
            historyScrobbledForTrack = true
            services.scrobbleTrack(historyTrackedTrack, Math.floor((historyStartedAt || Date.now()) / 1000))
        }
    }

    function quitApp() {
        if (appQuitting) return
        appQuitting = true
        finishHistoryTracking()
        persistBeforeExit()
        Qt.exit(exitCode)
    }

    function restartApp() {
        exitCode = 64
        quitApp()
    }

    function finishHistoryTracking() {
        pauseHistoryTracking()
        if (historyTrackedTrack && historyTrackedTrack.format !== "STREAM")
            library.recordListen(historyTrackedTrack, historyAccumulatedMs, historyRecordedForTrack)
        historyTrackedTrack = null
    }

    function refreshRadio() {
        if (!settingsInitialized || page !== "radio" || offlineBlackout || !svcRadio) return
        radioLoading = true
        services.fetchRadioStations(
            radioSearchQuery,
            radioCountryFilter,
            radioLanguageFilter,
            radioActiveTag === "ALL" ? "" : radioActiveTag,
            radioSortOrder,
            radioSortDescending)
    }

    function saveSetting(key, value) {
        if (settingsInitialized) appSettings.setValue(key, value)
    }

    // Called after the whole look changes, so a phone look isn't dated again and sent back.
    function noteLookChange() {
        const look = phoneRemote.look
        if (!settingsInitialized
            || (look.theme === appTheme && look.accent === accentName && look.customColor === customAccentColor))
            return
        phoneRemote.look = { theme: appTheme, accent: accentName, customColor: customAccentColor, changedAt: Date.now() }
    }

    function normalizeInAppShortcutBindings(bindings) {
        const source = bindings || {}
        const normalized = {}
        const used = {}
        for (const item of shortcutDefinitions.inAppActions) {
            const defaultSequence = shortcutDefinitions.toSequence(item.defaultKey)
            if (!defaultSequence) continue
            if (!Object.prototype.hasOwnProperty.call(source, item.action)) {
                used[defaultSequence] = true
                continue
            }
            // A cleared or reassigned action frees its default; invalid overrides fall back.
            const raw = source[item.action]
            const sequence = raw === "" ? "" : shortcutDefinitions.toSequence(raw)
            if (raw !== "" && (!sequence || sequence === defaultSequence)) used[defaultSequence] = true
        }
        for (const item of shortcutDefinitions.inAppActions) {
            if (!Object.prototype.hasOwnProperty.call(source, item.action)) continue
            const raw = source[item.action]
            if (raw === "") {
                normalized[item.action] = ""
                continue
            }
            const sequence = shortcutDefinitions.toSequence(raw)
            if (!sequence || sequence === shortcutDefinitions.toSequence(item.defaultKey) || used[sequence]) continue
            normalized[item.action] = sequence
            used[sequence] = true
        }
        return normalized
    }

    function inAppShortcut(action) {
        if (inAppShortcutBindings && inAppShortcutBindings.hasOwnProperty(action)) {
            return shortcutDefinitions.toSequence(inAppShortcutBindings[action])
        }
        return shortcutDefinitions.toSequence(shortcutDefinitions.defaultKey(action))
    }

    function setInAppShortcut(action, shortcut) {
        const matching = shortcutDefinitions.inAppActions.find(item => item.action === action)
        if (!matching) return
        const sequence = shortcutDefinitions.toSequence(shortcut)
        if (sequence.length > 0) {
            if (["Alt+Left", "Backspace"].includes(sequence)) {
                inAppShortcutRefused = true
                inAppShortcutStatus = qsTr("%1 is already assigned to %2").arg(shortcut).arg(qsTr("Back"))
                return
            }
            for (const item of shortcutDefinitions.inAppActions) {
                if (item.action !== action && inAppShortcut(item.action) === sequence) {
                    inAppShortcutRefused = true
                    inAppShortcutStatus = qsTr("%1 is already assigned to %2").arg(shortcut).arg(item.label)
                    return
                }
            }
        }
        const updated = Object.assign({}, inAppShortcutBindings)
        const defaultSequence = shortcutDefinitions.toSequence(matching.defaultKey)
        if (shortcut === matching.defaultKey || sequence === defaultSequence) delete updated[action]
        else updated[action] = sequence
        inAppShortcutBindings = updated
        inAppShortcutRefused = false
        inAppShortcutStatus = shortcut === "" ? qsTr("Shortcut cleared") : qsTr("Shortcut saved")
    }

    function shortcutAllowed(sequence) {
        if (sequence.length === 0) return false
        const item = window.activeFocusItem
        if (!item) return true
        if (item.isShortcutCapture === true) return false
        if (typeof item.cursorPosition === "undefined" && typeof item.selectedText === "undefined") return true
        return /^(Ctrl|Alt|Meta)\+/i.test(sequence)
            && !/^Ctrl\+(Shift\+)?(Left|Right|Home|End|Backspace|Delete|A|C|V|X|Y|Z)$/i.test(sequence)
    }

    function focusSearchInput() {
        searchPageLoader.item.searchInput.forceActiveFocus()
        searchPageLoader.item.searchInput.selectAll()
    }

    function dismissSearchFocus(point) {
        const contains = function(item) {
            return item && item.visible && item.contains(item.mapFromItem(appArea, point.x, point.y))
        }
        const libraryPage = libraryPageLoader.item
        const searchPage = searchPageLoader.item
        const radioPage = radioPageLoader.item
        const jellyfinPage = jellyfinPageLoader.item
        const subsonicPage = subsonicPageLoader.item
        if (contains(libraryPage ? libraryPage.searchBox : null) || contains(searchPage ? searchPage.searchBox : null) || contains(radioPage ? radioPage.searchBox : null) || contains(jellyfinPage ? jellyfinPage.searchBox : null) || contains(subsonicPage ? subsonicPage.searchBox : null) || contains(settingsSearchBar)) return
        settingsSearchBar.input.focus = false
        if (libraryPage) {
            libraryPage.searchInput.focus = false
            if (!libraryPage.appWindow.libSearchQuery.length && libraryPage.searchBox) libraryPage.searchBox.collapse()
        }
        if (searchPage) searchPage.searchInput.focus = false
        if (radioPage) {
            radioPage.searchInput.focus = false
            if (!radioPage.appWindow.radioSearchQuery.length && radioPage.searchBox) radioPage.searchBox.collapse()
        }
        if (jellyfinPage) {
            jellyfinPage.searchInput.focus = false
            if (!jellyfinPage.searchQuery.length && jellyfinPage.searchBox) jellyfinPage.searchBox.collapse()
        }
        if (subsonicPage) {
            subsonicPage.searchInput.focus = false
            if (!subsonicPage.searchQuery.length && subsonicPage.searchBox) subsonicPage.searchBox.collapse()
        }
    }

    onPageChanged: {
        settlePage()
        catalogDetailOpen = false
        if (settingsInitialized) appSettings.setValue("ui/page", page)
        if (page === "library" || page === "search") updateVisibleLibrary()
        if (page === "library") refreshLibraryGroups(library.catalogGroups())
        else clearLibraryGroups()
        if (settingsInitialized && page === "radio" && radioStations.length === 0) Qt.callLater(refreshRadio)
        if (page !== "radio") services.cancelRadioRequests()
        dismissSearchFocus(Qt.point(-1, -1))
    }
    onLibraryTabChanged: if (settingsInitialized) {
        appSettings.setValue("ui/libraryTab", window.libraryTab)
        if (libraryPageLoader.item) libraryPageLoader.item.searchInput.focus = false
    }
    onLibraryViewModeChanged: if (settingsInitialized) appSettings.setValue("ui/libraryViewMode", libraryViewMode)
    onRadioViewModeChanged: if (settingsInitialized) appSettings.setValue("radio/viewMode", radioViewMode)
    onSidebarCollapsedChanged: if (settingsInitialized) appSettings.setValue("ui/sidebarCollapsed", sidebarCollapsed)
    onSettingsSectionChanged: if (settingsInitialized) appSettings.setValue("ui/settingsSection", settingsSection)
    onLibSearchQueryChanged: {
        updateVisibleLibrary()
    }
    onSearchQueryChanged: {
        updateVisibleLibrary()
    }
    onActiveFormatFilterChanged: {
        if (settingsInitialized) appSettings.setValue("search/formatFilter", activeFormatFilter)
        updateVisibleLibrary()
    }
    onRadioSearchQueryChanged: {}
    onRadioActiveTagChanged: if (settingsInitialized) appSettings.setValue("radio/activeTag", radioActiveTag)
    onRadioCountryFilterChanged: if (settingsInitialized) appSettings.setValue("radio/country", radioCountryFilter)
    onRadioLanguageFilterChanged: if (settingsInitialized) appSettings.setValue("radio/language", radioLanguageFilter)
    onRadioSortOrderChanged: if (settingsInitialized) appSettings.setValue("radio/sortOrder", radioSortOrder)
    onRadioSortDescendingChanged: if (settingsInitialized) appSettings.setValue("radio/sortDescending", radioSortDescending)
    onMiniPlayerAlwaysOnTopChanged: {
        saveSetting("ui/miniPlayerAlwaysOnTop", miniPlayerAlwaysOnTop)
        if (miniPlayerWindow && miniPlayerWindow.visible) player.setWindowAlwaysOnTop(miniPlayerWindow, miniPlayerAlwaysOnTop)
    }
    onResumeQueueOnLaunchChanged: saveSetting("player/resumeQueueOnLaunch", resumeQueueOnLaunch)
    onOfflineBlackoutChanged: {
        if (offlineBlackout) speakers.choose("")
        else downloadSync.restart()
        saveSetting("network/offlineBlackout", offlineBlackout)
        streaming.setBlackoutEnabled(offlineBlackout)
        services.setBlackoutEnabled(offlineBlackout)
        if (!offlineBlackout) services.sendScrobbles()
        if (!offlineBlackout && settingsInitialized) likesSync.restart()
        libraryLyricsTimer.restart()
        const path = player.currentTrack ? player.currentTrack.filePath || "" : ""
        if (offlineBlackout && (/^(subsonic|jellyfin):/.test(path) || /^https?:/i.test(path))) player.stop()
    }
    // The desktop may refuse after asking. Only Settings choices are saved, so a refusal asks again next launch.
    Connections {
        target: globalShortcuts
        function onEnabledChanged() { window.globalShortcutsEnabled = globalShortcuts.enabled }
    }
    onGlobalShortcutsEnabledChanged: {
        globalShortcuts.setEnabled(globalShortcutsEnabled)
        if (globalShortcuts.enabled !== globalShortcutsEnabled)
            globalShortcutsEnabled = globalShortcuts.enabled
    }
    function chooseGlobalShortcuts(value) {
        saveSetting("ui/globalShortcutsEnabled", value)
        globalShortcutsEnabled = value
    }
    onInAppShortcutBindingsChanged: {
        const normalized = normalizeInAppShortcutBindings(inAppShortcutBindings)
        if (JSON.stringify(normalized) !== JSON.stringify(inAppShortcutBindings)) {
            inAppShortcutBindings = normalized
            return
        }
        if (settingsInitialized) saveSetting("ui/inAppShortcuts", JSON.stringify(inAppShortcutBindings))
    }
    onLyricsFontSizeChanged: saveSetting("lyrics/fontSize", lyricsFontSize)
    onAppFontChanged: saveSetting("ui/font", appFont)
    onLyricsFontChanged: saveSetting("lyrics/font", lyricsFont)
    onLibraryLyricsEnabledChanged: {
        saveSetting("lyrics/fetchLibrary", libraryLyricsEnabled)
        libraryLyricsTimer.restart()
    }
    onLyricsFontWeightChanged: saveSetting("lyrics/fontWeight", lyricsFontWeight)
    onAccentNameChanged: {
        saveSetting("ui/accentName", accentName)
        Qt.callLater(noteLookChange)
    }
    onCustomAccentColorChanged: {
        saveSetting("ui/customAccentColor", customAccentColor)
        Qt.callLater(noteLookChange)
    }
    onAlbumArtRadiusChanged: saveSetting("ui/albumArtRadius", albumArtRadius)
    onNowPlayingBackdropChanged: saveSetting("player/nowPlayingBackdrop", nowPlayingBackdrop)
    function visualizerStyle(value) {
        // Older settings stored a plain on/off.
        if (value === true || value === "true") return "meter"
        return ["meter", "dots", "lines"].includes(String(value)) ? String(value) : "off"
    }

    onNowPlayingVisualizerChanged: saveSetting("player/nowPlayingVisualizer", nowPlayingVisualizer)

    function validDownloadRules(value) {
        const rules = value || {}
        const pick = (choice, options, fallback) => options.includes(Number(choice)) ? Number(choice) : fallback
        return {
            liked: rules.liked === true || rules.liked === "true",
            mostPlayed: pick(rules.mostPlayed, [0, 25, 50, 100, 250], 0),
            recent: pick(rules.recent, [0, 25, 50, 100], 0),
            kbps: pick(rules.kbps, [0, 320, 256, 192, 128], 0),
            limitGb: pick(rules.limitGb, [1, 2, 5, 10, 20], 5)
        }
    }
    onDownloadRulesChanged: {
        saveSetting("downloads/rules", downloadRules)
        downloadSync.restart()
    }

    // Liked, then most played, then latest played. An empty server list, as offline, leaves downloads alone.
    function syncDownloads() {
        const remote = streaming.remoteTracks
        // Blackout lists only downloaded songs, so planning would drop pending ones.
        if (!settingsInitialized || offlineBlackout || streaming.remoteLibraryLoading || remote.length === 0) return
        const remotePaths = new Set(remote.map(track => track.filePath))
        const wanted = new Set()
        const add = path => { if (remotePaths.has(path)) wanted.add(path) }
        if (downloadRules.liked)
            remote.filter(track => isFavorite(track.filePath)).forEach(track => add(track.filePath))
        if (downloadRules.mostPlayed > 0)
            remote.map(track => track.filePath).filter(path => (playCounts[path] || 0) > 0)
                .sort((a, b) => playCounts[b] - playCounts[a]).slice(0, downloadRules.mostPlayed).forEach(add)
        if (downloadRules.recent > 0)
            library.recentServerPaths(downloadRules.recent).forEach(add)
        streaming.syncDownloads([...wanted], downloadRules.limitGb * 1024 * 1024 * 1024, downloadRules.kbps)
    }

    function removeDownloads() {
        downloadRules = Object.assign({}, downloadRules, { liked: false, mostPlayed: 0, recent: 0 })
        streaming.removeDownloads()
    }

    Timer {
        id: downloadSync
        interval: 5000
        onTriggered: syncDownloads()
    }
    // Sends likes that never reached the scrobbling accounts, such as ones made offline or that failed. Waits for
    // the library and servers to load after launch, and runs again after a sign-in or going back online.
    Timer {
        id: likesSync
        interval: 60000
        onTriggered: if (!offlineBlackout) loveAllFavorites()
    }
    onMatchPhoneLookChanged: saveSetting("phone/matchLook", matchPhoneLook)
    onSeekBarStyleChanged: saveSetting("player/seekBarStyle", seekBarStyle)
    onFloatingPlayerBarChanged: saveSetting("ui/floatingPlayerBar", floatingPlayerBar)
    onPlayerBarGlassChanged: saveSetting("ui/playerBarGlass", playerBarGlass)
    onPlayerBarBlurChanged: saveSetting("ui/playerBarBlur", playerBarBlur)
    onAppThemeChanged: {
        saveSetting("ui/appTheme", appTheme)
        Qt.callLater(noteLookChange)
        if (appTheme === "black" || appTheme === "dark") systemDarkTheme = appTheme
    }
    onSystemDarkThemeChanged: saveSetting("ui/systemDarkTheme", systemDarkTheme)
    onShowRemainingTimeChanged: {
        saveSetting("player/showRemainingTime", showRemainingTime)
        if (miniPlayerWindow && miniPlayerWindow.showRemainingTime !== showRemainingTime) {
            miniPlayerWindow.showRemainingTime = showRemainingTime
        }
    }
    onDefaultLaunchPageChanged: saveSetting("ui/defaultLaunchPage", defaultLaunchPage)
    onSidebarOrderChanged: saveSetting("ui/sidebarOrder", JSON.stringify(sidebarOrder))
    onSidebarHiddenChanged: saveSetting("ui/sidebarHidden", JSON.stringify(sidebarHidden))
    onTrackDensityChanged: saveSetting("ui/trackDensity", trackDensity)
    onShowFormatBadgesChanged: saveSetting("ui/showFormatBadges", showFormatBadges)
    onIgnoreShortClipsChanged: {
        saveSetting("library/ignoreShortClips", ignoreShortClips)
        updateVisibleLibrary()
    }
    onShortClipSecondsChanged: {
        saveSetting("library/shortClipSeconds", shortClipSeconds)
        updateVisibleLibrary()
    }
    onSleepFadeOutChanged: saveSetting("player/sleepFadeOut", sleepFadeOut)
    onAutoplayEnabledChanged: saveSetting("player/autoplayEnabled", autoplayEnabled)
    onAutoplayEverySourceChanged: {
        saveSetting("player/autoplayEverySource", autoplayEverySource)
        // Songs still being picked may come from the wrong source now.
        if (similarRequestedFor) {
            similarRequestedFor = ""
            topUpQueue()
        }
    }
    onCrossfadeSecondsChanged: saveSetting("player/crossfadeSeconds", crossfadeSeconds)
    onVolumeLimitEnabledChanged: {
        saveSetting("player/volumeLimitEnabled", volumeLimitEnabled)
        applyVolumeLimit()
    }
    onMaxVolumePercentChanged: {
        saveSetting("player/maxVolumePercent", maxVolumePercent)
        applyVolumeLimit()
    }
    onReplayGainModeChanged: {
        player.setReplayGainMode(replayGainMode)
        saveSetting("player/replayGainMode", replayGainMode)
    }
    onPreferLocalLyricsChanged: saveSetting("lyrics/preferLocal", preferLocalLyrics)
    onEmbedCoversInFilesChanged: saveSetting("covers/embedInFiles", embedCoversInFiles)
    onLyricsAlignmentChanged: saveSetting("lyrics/alignment", lyricsAlignment)
    onLyricsActiveStyleChanged: saveSetting("lyrics/activeStyle", lyricsActiveStyle)
    onCloseToTrayChanged: saveSetting("ui/closeToTray", closeToTray)
    onStartMinimizedToTrayChanged: saveSetting("ui/startMinimizedToTray", startMinimizedToTray)
    onNowPlayingNotificationsChanged: saveSetting("ui/nowPlayingNotifications", nowPlayingNotifications)
    onSvcLrclibChanged: {
        saveSetting("services/lrclib", svcLrclib)
        libraryLyricsTimer.restart()
    }
    onSvcRadioChanged: {
        saveSetting("services/radio", svcRadio)
        if (!svcRadio) services.cancelRadioRequests()
    }
    onSvcDeezerChanged: saveSetting("services/deezer", svcDeezer)
    onSvcItunesChanged: saveSetting("services/itunes", svcItunes)
    onSvcAudiodbChanged: saveSetting("services/audiodb", svcAudiodb)
    onSvcWikiChanged: saveSetting("services/wiki", svcWiki)
    onSvcArchiveChanged: saveSetting("services/archive", svcArchive)
    onSvcDiscordChanged: saveSetting("services/discord", svcDiscord)
    onHomeSectionsChanged: saveSetting("home/sections", JSON.stringify(homeSections))
    onPlayerBarButtonsChanged: saveSetting("player/barButtons", JSON.stringify(playerBarButtons))

    // The settings file keeps the codes only where there's no password store.
    function saveRemoteCodes() {
        if (phoneRemote.codesUnread)
            return
        const stored = phoneRemote.saveCodes()
        appSettings.setValue("services/phoneRemoteCode", stored ? "" : phoneRemote.code)
        appSettings.setValue("services/phoneRemotePhones", stored ? "[]" : JSON.stringify(phoneRemote.pairedPhones))
    }

    function savedChoices(saved, defaults) {
        let list = []
        try {
            list = JSON.parse(saved || "[]")
        } catch (e) {
            list = []
        }
        const known = defaults.map(choice => choice.id)
        const kept = (Array.isArray(list) ? list : []).filter(choice => choice && known.includes(choice.id))
            .map(choice => ({ id: choice.id, shown: choice.shown !== false }))
        const missing = defaults.filter(choice => !kept.some(other => other.id === choice.id))
        return kept.concat(missing)
    }
    onSvcPhoneRemoteChanged: saveSetting("services/phoneRemote", svcPhoneRemote)
    onAutoBackupModeChanged: {
        saveSetting("backup/autoMode", autoBackupMode)
        autoBackupTimer.soon()
    }
    onAutoBackupDaysChanged: {
        saveSetting("backup/autoDays", autoBackupDays)
        autoBackupTimer.soon()
    }
    // Kept until a backup is saved there, through a restart or a failed write.
    onAutoBackupFolderNewChanged: saveSetting("backup/autoFolderNew", autoBackupFolderNew)
    onAutoBackupFolderChanged: {
        saveSetting("backup/autoFolder", autoBackupFolder)
        autoBackupTimer.soon()
    }
    Timer {
        id: autoBackupTimer
        interval: 120000
        repeat: true
        running: settingsInitialized && autoBackupMode !== "off"
        onTriggered: {
            interval = 3600000
            window.runAutoBackupIfDue()
        }
        function soon() {
            if (!settingsInitialized || autoBackupMode === "off") return
            interval = 5000
            restart()
        }
    }
    function chooseAutoBackupFolder() {
        autoBackupFolderDialog.open()
    }
    function runAutoBackupIfDue() {
        if (!autoBackupFolderNew && !Backup.autoBackupDue(autoBackupMode, autoBackupDays, autoBackupLastAt, Date.now())) return
        if (!autoBackupFolder) {
            autoBackupProblem = qsTr("Choose a folder to save automatic backups to.")
            return
        }
        const data = backupData()
        if (Backup.skipsEmptyBackup(data, autoBackupLastAt, appSettings.hasAutoBackup(autoBackupFolder))) return
        const problem = appSettings.saveAutoBackup(autoBackupFolder, JSON.stringify(data, null, 2))
        if (problem === "") {
            autoBackupLastAt = Date.now()
            saveSetting("backup/autoLastAt", autoBackupLastAt)
            autoBackupProblem = ""
            autoBackupFolderNew = false
        } else {
            autoBackupProblem = problem === "missing"
                ? qsTr("The backup folder can't be found. If it's on a drive, connect it. CassetteCat tries again in an hour.")
                : qsTr("The last automatic backup couldn't be saved. CassetteCat tries again in an hour.")
        }
    }
    onScrobbleListenBrainzEnabledChanged: saveSetting("scrobble/listenbrainz_enabled", scrobbleListenBrainzEnabled)
    onScrobbleLibreFmEnabledChanged: saveSetting("scrobble/librefm_enabled", scrobbleLibreFmEnabled)
    onScrobbleLastFmEnabledChanged: saveSetting("scrobble/lastfm_enabled", scrobbleLastFmEnabled)
    onLyricsSyncOffsetMsChanged: if (settingsInitialized) {
        if (player.currentTrack && player.currentTrack.filePath) appSettings.setValue(lyricsSyncKey(player.currentTrack), lyricsSyncOffsetMs)
        parsedLyrics = parseLrc(player.currentLyrics)
        updateActiveLyric()
    }

    onSongSortMetricChanged: {
        if (settingsInitialized) appSettings.setValue("sort/songMetric", songSortMetric)
        updateVisibleLibrary()
    }
    onSongSortAscendingChanged: {
        if (settingsInitialized) appSettings.setValue("sort/songAscending", songSortAscending)
        updateVisibleLibrary()
    }
    onArtistSortMetricChanged: {
        saveSetting("sort/artistMetric", artistSortMetric)
        refreshVisibleLibraryGroups()
    }
    onArtistSortAscendingChanged: {
        saveSetting("sort/artistAscending", artistSortAscending)
        refreshVisibleLibraryGroups()
    }
    onAlbumSortMetricChanged: {
        saveSetting("sort/albumMetric", albumSortMetric)
        refreshVisibleLibraryGroups()
    }
    onAlbumSortAscendingChanged: {
        saveSetting("sort/albumAscending", albumSortAscending)
        refreshVisibleLibraryGroups()
    }
    onGenreSortMetricChanged: {
        saveSetting("sort/genreMetric", genreSortMetric)
        refreshVisibleLibraryGroups()
    }
    onGenreSortAscendingChanged: {
        saveSetting("sort/genreAscending", genreSortAscending)
        refreshVisibleLibraryGroups()
    }
    onFolderSortMetricChanged: if (settingsInitialized) appSettings.setValue("sort/folderMetric", folderSortMetric)
    onFolderSortAscendingChanged: if (settingsInitialized) appSettings.setValue("sort/folderAscending", folderSortAscending)
    onSongFilterModeChanged: {
        if (settingsInitialized) appSettings.setValue("sort/songFilterMode", songFilterMode)
        updateVisibleLibrary()
    }

    onFavoriteTracksChanged: {
        if (settingsInitialized) appSettings.setValue("library/favorites", JSON.stringify(favoriteTracks))
        downloadSync.restart()
        phoneRemote.favoritePaths = Object.keys(favoriteTracks)
        if (songFilterMode === "FAVORITES") updateVisibleLibrary()
        if (quickPicks.length > 0)
            forgottenFavs = library.homeRecommendations(playCounts, seenAt, favoriteTracks, playbackHistory).forgottenFavs
    }
    onPlaylistsChanged: {
        if (settingsInitialized) appSettings.setValue("library/playlists", JSON.stringify(playlists))
    }
    onPlayCountsChanged: {
        if (settingsInitialized) appSettings.saveData("play-counts", JSON.stringify(playCounts), "library/playCounts")
        downloadSync.restart()
        // Refreshes Home once for all the changes a song start makes.
        Qt.callLater(refreshHomeActivity)
    }
    onSeenAtChanged: {
        if (settingsInitialized) appSettings.saveData("seen-at", JSON.stringify(seenAt), "library/seenAt")
        library.setAddedDates(seenAt)
        if (albumSortMetric === "added") refreshVisibleLibraryGroups()
        Qt.callLater(refreshHomeActivity)
    }
    onExcludedFoldersChanged: {
        saveSetting("library/excludedFolders", JSON.stringify(excludedFolders))
        updateVisibleLibrary()
    }
    onPlaybackQueueChanged: if (settingsInitialized) appSettings.setValue("player/queue", savedTrackPaths(playbackQueue))
    onOriginalPlaybackQueueChanged: if (settingsInitialized) appSettings.setValue("player/originalQueue", savedTrackPaths(originalPlaybackQueue))
    onPlaybackHistoryChanged: {
        if (settingsInitialized) appSettings.setValue("player/history", savedTrackPaths(playbackHistory))
        Qt.callLater(refreshHomeActivity)
    }
    onRepeatModeChanged: {
        if (settingsInitialized) appSettings.setValue("player/repeatMode", repeatMode)
        if (typeof mpris !== "undefined" && mpris && mpris.repeatMode !== repeatMode) {
            mpris.repeatMode = repeatMode
        }
        phoneRemote.repeatMode = repeatMode
    }

    onPagesAwayChanged: if (pagesAway) trayMemoryTimer.restart()

    // Once dropped pages are gone, so their memory returns to the system.
    Timer {
        id: trayMemoryTimer
        interval: 2000
        onTriggered: {
            if (!window.pagesAway)
                return
            gc()
            tray.releaseMemory(window)
        }
    }

    // Hidden or minimized says nothing about the size to return to.
    property bool wasMaximized: appSettings.value("window/maximized", false) === true
        || appSettings.value("window/maximized", false) === "true"

    function restoreWindow() {
        if (wasMaximized)
            window.showMaximized()
        else
            window.showNormal()
        window.raise()
        window.requestActivate()
    }

    // Windows restores a frameless window as Windowed, even if minimized while maximized.
    property bool restoringFromMinimized: false
    // Leaving full screen passes through Windowed at the full-screen size.
    property bool leavingFullScreen: false

    onVisibilityChanged: {
        if (window.visibility === Window.Hidden || window.visibility === Window.Minimized)
            window.releaseResources()
        if (window.visibility === Window.Minimized) {
            restoringFromMinimized = true
            return
        }
        if (leavingFullScreen) {
            if (window.visibility !== Window.Maximized)
                return
            leavingFullScreen = false
        }
        if (restoringFromMinimized) {
            restoringFromMinimized = false
            if (wasMaximized && window.visibility === Window.Windowed) {
                window.showMaximized()
                return
            }
        }
        // Windowed while loading, before the saved state applies.
        if (settingsInitialized && (window.visibility === Window.Windowed || window.visibility === Window.Maximized)) {
            const isMax = (window.visibility === Window.Maximized)
            wasMaximized = isMax
            appSettings.setValue("window/maximized", isMax)
            if (!isMax && window.width > 400 && window.height > 300) saveWindowGeometry()
        }
    }

    // Maximized and full-screen sizes aren't the window's own.
    readonly property bool geometryRestorable: visibility !== Window.Maximized && visibility !== Window.FullScreen
    // Each save rewrites the settings file, so it waits for the drag to settle.
    Timer {
        id: geometrySaveTimer
        interval: 500
        onTriggered: if (window.geometryRestorable) window.saveWindowGeometry()
    }
    onWidthChanged: if (settingsInitialized) geometrySaveTimer.restart()
    onHeightChanged: if (settingsInitialized) geometrySaveTimer.restart()
    onXChanged: if (settingsInitialized) geometrySaveTimer.restart()
    onYChanged: if (settingsInitialized) geometrySaveTimer.restart()

    function saveWindowGeometry() {
        const geometry = {}
        if (window.width > 400) geometry["window/width"] = window.width
        if (window.height > 300) geometry["window/height"] = window.height
        if (window.x >= 0) geometry["window/x"] = window.x
        if (window.y >= 0) geometry["window/y"] = window.y
        appSettings.setValues(geometry)
    }
    onClosing: function(close) {
        persistBeforeExit()
        if (!appQuitting && closeToTray && tray.available) {
            close.accepted = false
            window.hide()
            tray.notifyHidden()
        } else if (!appQuitting && miniPlayerWindow && miniPlayerWindow.visible) {
            close.accepted = false
            window.hide()
        } else if (!appQuitting && Qt.platform.os === "osx") {
            // Mac apps keep running when their window closes.
            close.accepted = false
            window.hide()
        } else if (!appQuitting) {
            appQuitting = true
            finishHistoryTracking()
            Qt.quit()
        }
    }

    // Also runs when only hiding; quitting finishes its listen separately.
    function persistBeforeExit() {
        libraryTagScan.save()
        persistPlayerState()
        if (window.geometryRestorable) saveWindowGeometry()
        appSettings.setValue("window/maximized", wasMaximized)
        appSettings.setValues({
            "ui/page": page,
            "ui/homeScrollPosition": homeScrollPosition,
            "ui/libraryTab": libraryTab,
            "ui/libraryViewMode": libraryViewMode,
            "ui/sidebarCollapsed": sidebarCollapsed,
            "ui/accentName": accentName,
            "ui/customAccentColor": customAccentColor,
            "ui/albumArtRadius": albumArtRadius,
            "search/formatFilter": activeFormatFilter,
            "radio/activeTag": radioActiveTag,
            "radio/country": radioCountryFilter,
            "radio/language": radioLanguageFilter,
            "radio/sortOrder": radioSortOrder,
            "radio/sortDescending": radioSortDescending,
            "radio/viewMode": radioViewMode,
            "ui/miniPlayerAlwaysOnTop": miniPlayerAlwaysOnTop,
            "ui/inAppShortcuts": JSON.stringify(inAppShortcutBindings),
            "ui/nowPlayingNotifications": nowPlayingNotifications,
            "player/resumeQueueOnLaunch": resumeQueueOnLaunch,
            "player/nowPlayingMode": nowPlayingMode,
            "ui/closeToTray": closeToTray,
            "ui/startMinimizedToTray": startMinimizedToTray,
            "ui/defaultLaunchPage": defaultLaunchPage,
            "ui/sidebarOrder": JSON.stringify(sidebarOrder),
            "ui/sidebarHidden": JSON.stringify(sidebarHidden),
            "ui/settingsSection": settingsSection,
            "ui/trackDensity": trackDensity,
            "ui/showFormatBadges": showFormatBadges,
            "library/ignoreShortClips": ignoreShortClips,
            "library/shortClipSeconds": shortClipSeconds,
            "lyrics/fontSize": lyricsFontSize,
            "ui/font": appFont,
            "lyrics/font": lyricsFont,
            "lyrics/fetchLibrary": libraryLyricsEnabled,
            "lyrics/fontWeight": lyricsFontWeight,
            "player/nowPlayingBackdrop": nowPlayingBackdrop,
            "player/nowPlayingVisualizer": nowPlayingVisualizer,
            "downloads/rules": downloadRules,
            "phone/matchLook": matchPhoneLook,
            "player/seekBarStyle": seekBarStyle,
            "ui/floatingPlayerBar": floatingPlayerBar,
            "ui/playerBarGlass": playerBarGlass,
            "ui/playerBarBlur": playerBarBlur,
            "ui/appTheme": appTheme,
            "player/showRemainingTime": showRemainingTime,
            "lyrics/alignment": lyricsAlignment,
            "lyrics/activeStyle": lyricsActiveStyle,
            "lyrics/preferLocal": preferLocalLyrics,
            "player/autoplayEnabled": autoplayEnabled,
            "player/autoplayEverySource": autoplayEverySource,
            "player/crossfadeSeconds": crossfadeSeconds,
            "player/sleepFadeOut": sleepFadeOut,
            "player/volumeLimitEnabled": volumeLimitEnabled,
            "player/maxVolumePercent": maxVolumePercent,
            "player/replayGainMode": replayGainMode,
            "network/offlineBlackout": offlineBlackout,
            "services/lrclib": svcLrclib,
            "services/radio": svcRadio,
            "services/deezer": svcDeezer,
            "services/itunes": svcItunes,
            "services/audiodb": svcAudiodb,
            "services/wiki": svcWiki,
            "services/archive": svcArchive,
            "services/discord": svcDiscord,
            "home/sections": JSON.stringify(homeSections),
            "player/barButtons": JSON.stringify(playerBarButtons),
            "services/phoneRemote": svcPhoneRemote,
            "scrobble/listenbrainz_enabled": scrobbleListenBrainzEnabled,
            "scrobble/listenbrainz_user": scrobbleListenBrainzUser,
            "scrobble/librefm_enabled": scrobbleLibreFmEnabled,
            "scrobble/librefm_user": scrobbleLibreFmUser,
            "scrobble/lastfm_enabled": scrobbleLastFmEnabled,
            "scrobble/lastfm_user": scrobbleLastFmUser,
            "sort/songMetric": songSortMetric,
            "sort/songAscending": songSortAscending,
            "sort/artistMetric": artistSortMetric,
            "sort/artistAscending": artistSortAscending,
            "sort/albumMetric": albumSortMetric,
            "sort/albumAscending": albumSortAscending,
            "sort/genreMetric": genreSortMetric,
            "sort/genreAscending": genreSortAscending,
            "sort/folderMetric": folderSortMetric,
            "sort/folderAscending": folderSortAscending,
            "sort/songFilterMode": songFilterMode,
            "player/repeatMode": repeatMode,
            "player/volume": fadeOutTimer.running ? fadeOutTimer.preFadeVolume : player.volume,
            "player/shuffleEnabled": player.shuffleEnabled,
            "library/excludedFolders": JSON.stringify(excludedFolders),
            "library/favorites": JSON.stringify(favoriteTracks),
            "library/playlists": JSON.stringify(playlists)
        })
        appSettings.sync()
    }

    function setBackupStatus(message, failed) {
        // The setup sheet has no Settings page to show the result.
        if (!settingsLoader.item) {
            playlistStatus = message
            return
        }
        settingsLoader.item.backupStatus = message
        settingsLoader.item.backupFailed = !!failed
    }

    // False when play counts or added dates couldn't be saved.
    function restoreBackup(data) {
        // Either list may hold a station's sign-in.
        const stationsHere = (radioFavoriteStations || []).concat(radioCustomStations || [])
        const favoriteStations = data.radioFavorites ? Backup.keepingSignIns(data.radioFavorites, stationsHere) : null
        const customStations = data.radioCustomStations ? Backup.keepingSignIns(data.radioCustomStations, stationsHere) : null
        // Left out of backups, a station's sign-in comes back from the stations here and those restored.
        const stations = stationsHere.concat(favoriteStations || [], customStations || [])
        const signedAddress = Backup.signedAddressOf(stations)
        Object.keys(Backup.settings).filter(name => data[name] !== undefined).forEach(name => window[name] = data[name])
        if (data.nowPlayingVisualizer !== undefined) nowPlayingVisualizer = visualizerStyle(data.nowPlayingVisualizer)
        if (data.downloadRules) downloadRules = validDownloadRules(data.downloadRules)
        if (data.sidebarOrder) setSidebarPages(data.sidebarOrder, data.sidebarHidden || [])
        // Replaces same-id playlists; newer ones stay.
        if (data.playlists) {
            const restored = Backup.playlistPaths(data.playlists, signedAddress)
            const restoredIds = new Set(restored.map(playlist => playlist.id))
            playlists = restored.concat(playlists.filter(playlist => !restoredIds.has(playlist.id)))
        }
        if (data.globalShortcutsEnabled !== undefined) chooseGlobalShortcuts(data.globalShortcutsEnabled)
        if (data.globalShortcutBindings && globalShortcuts.supported) {
            globalShortcuts.setShortcuts(data.globalShortcutBindings)
            for (const action in globalShortcuts.shortcuts)
                appSettings.setValue("ui/globalShortcut/" + action, globalShortcuts.shortcuts[action])
        }
        if (data.inAppShortcutBindings) {
            inAppShortcutBindings = normalizeInAppShortcutBindings(
                Object.assign({}, shortcutDefinitions.defaultBindings(), data.inAppShortcutBindings))
            appSettings.setValue("ui/inAppShortcuts", JSON.stringify(inAppShortcutBindings))
        }
        if (data.equalizer) player.setEqualizer(data.equalizer)
        if (data.equalizerPresets) player.equalizerPresets = data.equalizerPresets
        if (favoriteStations) {
            radioFavoriteStations = favoriteStations
            appSettings.setValue("radio/favorites", JSON.stringify(radioFavoriteStations))
        }
        if (customStations) {
            radioCustomStations = customStations
            appSettings.setValue("radio/customStations", JSON.stringify(radioCustomStations))
        }
        if (data.homeSections) homeSections = savedChoices(JSON.stringify(data.homeSections), defaultHomeSections)
        if (data.playerBarButtons)
            playerBarButtons = savedChoices(JSON.stringify(data.playerBarButtons), defaultPlayerBarButtons)
        if (data.favoriteTracks) {
            const signedLike = Backup.signedAddressOf(stations, normalizedPlaylistPath)
            favoriteTracks = Object.assign({}, favoriteTracks, Backup.rekeyed(data.favoriteTracks, signedLike, (a, b) => a || b))
        }
        if (data.playCounts)
            playCounts = Backup.combined(playCounts, Backup.rekeyed(numberMap(data.playCounts), signedAddress, Math.max), Math.max)
        if (data.seenAt)
            seenAt = Backup.combined(seenAt, Backup.rekeyed(numberMap(data.seenAt), signedAddress, Math.min), Math.min)
        reconcileLibraryMaps()
        appSettings.sync()
        const playsSaved = appSettings.saveData("play-counts", JSON.stringify(playCounts), "library/playCounts")
        const datesSaved = appSettings.saveData("seen-at", JSON.stringify(seenAt), "library/seenAt")
        return playsSaved && datesSaved
    }

    function toggleMiniPlayer() {
        if (!miniPlayerWindow) {
            miniPlayerLoader.active = true
            return
        }
        if (!miniPlayerWindow.visible) {
            showMiniPlayer()
        } else {
            miniPlayerWindow.visible = false
            window.restoreWindow()
        }
    }

    function showMiniPlayer() {
        if (!miniPlayerWindow) return
        miniPlayerWindow.x = Math.max(20, window.x + Math.round((window.width - miniPlayerWindow.width) / 2))
        miniPlayerWindow.y = Math.max(20, window.y + Math.round((window.height - miniPlayerWindow.height) / 2))
        miniPlayerWindow.visible = true
        player.setWindowAlwaysOnTop(miniPlayerWindow, miniPlayerAlwaysOnTop)
        miniPlayerWindow.requestActivate()
        if (window.visible) window.showMinimized()
    }

    function toggleFullScreen() {
        if (visibility !== Window.FullScreen) {
            showFullScreen()
        } else if (wasMaximized) {
            leavingFullScreen = true
            windowFrame.showMaximizedFromFullScreen(window)
        } else {
            showNormal()
        }
    }

    Shortcut {
        sequence: inAppShortcut("fullScreen")
        enabled: shortcutAllowed(sequence)
        onActivated: toggleFullScreen()
    }

    Shortcut {
        sequence: inAppShortcut("toggleMiniPlayer")
        enabled: shortcutAllowed(sequence)
        onActivated: toggleMiniPlayer()
    }

    Shortcut {
        sequence: inAppShortcut("toggleSidebar")
        enabled: shortcutAllowed(sequence)
        onActivated: sidebarCollapsed = !sidebarCollapsed
    }

    function openSearchPage() {
        nowPlayingOpen = false
        catalogDetailOpen = false
        page = "search"
        // Unloaded in the tray while shownPage stays "search".
        if (shownPage === "search" && searchPageLoader.item) focusSearchInput()
        else searchPageLoader.focusOnShow = true
    }

    Shortcut {
        sequence: inAppShortcut("search")
        enabled: shortcutAllowed(sequence)
        onActivated: {
            catalogDetailOpen = false
            const loaders = { library: libraryPageLoader, radio: radioPageLoader, jellyfin: jellyfinPageLoader, subsonic: subsonicPageLoader, stats: listeningRecordPageLoader }
            const pageItem = !nowPlayingOpen && loaders[page] ? loaders[page].item : null
            const box = pageItem ? pageItem.searchBox : !nowPlayingOpen && page === "settings" ? settingsSearchBar : null
            if (box && box.visible && box.enabled) box.expand()
            else openSearchPage()
        }
    }

    Shortcut {
        sequence: inAppShortcut("quickSwitcher")
        enabled: shortcutAllowed(sequence)
        onActivated: openSearchPage()
    }

    Shortcut {
        sequence: inAppShortcut("closePlayerView")
        // Two enabled shortcuts on one key are both ignored as ambiguous.
        enabled: shortcutAllowed(sequence) && openDialogs === 0
        onActivated: {
            if (visibility === Window.FullScreen) toggleFullScreen()
            else goBack()
        }
    }

    function goBack() {
        if (nowPlayingOpen) nowPlayingOpen = false
        else if (catalogDetailOpen) closeCatalogDetail()
        else if (page === "stats" && listeningRecordPageLoader.item) listeningRecordPageLoader.item.goBack()
    }

    Shortcut {
        sequences: [StandardKey.Back]
        // Backspace is Back on Windows, where it undoes the last tapped lyric line meanwhile.
        enabled: shortcutAllowed("Alt+Left") && openDialogs === 0 && !lyricsTapSyncing
        onActivated: goBack()
    }

    Shortcut {
        sequence: "Alt+Left"
        enabled: shortcutAllowed("Alt+Left") && openDialogs === 0 && lyricsTapSyncing
        onActivated: goBack()
    }

    TapHandler {
        enabled: openDialogs === 0
        acceptedButtons: Qt.BackButton
        onTapped: goBack()
    }

    Shortcut {
        sequence: "Backspace"
        enabled: lyricsTapSyncing && shortcutAllowed(sequence)
        onActivated: lyricsTapStamps = lyricsTapStamps.slice(0, -1)
    }

    Shortcut {
        sequence: inAppShortcut("playPause")
        enabled: shortcutAllowed(sequence)
        onActivated: {
            if (lyricsTapSyncing) {
                stampLyricLine()
            } else {
                playOrPause()
            }
        }
    }

    Shortcut {
        sequence: inAppShortcut("volumeUp")
        enabled: shortcutAllowed(sequence)
        onActivated: setPlayerVolume(player.volume + 0.05)
    }

    Shortcut {
        sequence: inAppShortcut("volumeDown")
        enabled: shortcutAllowed(sequence)
        onActivated: setPlayerVolume(player.volume - 0.05)
    }

    Shortcut {
        sequence: inAppShortcut("seekForward")
        enabled: shortcutAllowed(sequence)
        onActivated: player.seek(Math.min(player.duration, player.position + 5000))
    }

    Shortcut {
        sequence: inAppShortcut("seekBackward")
        enabled: shortcutAllowed(sequence)
        onActivated: player.seek(Math.max(0, player.position - 5000))
    }

    Shortcut {
        sequence: inAppShortcut("nowPlayingNext")
        enabled: nowPlayingOpen && shortcutAllowed(sequence)
        onActivated: window.playNext()
    }

    Shortcut {
        sequence: inAppShortcut("nowPlayingPrevious")
        enabled: nowPlayingOpen && shortcutAllowed(sequence)
        onActivated: window.playPrevious()
    }

    Shortcut {
        sequence: inAppShortcut("mute")
        enabled: shortcutAllowed(sequence)
        property real audibleVolume: 0.8
        onActivated: {
            if (player.volume > 0.001) {
                audibleVolume = player.volume
                setPlayerVolume(0.0)
            } else {
                setPlayerVolume(audibleVolume)
            }
        }
    }

    function toggleMaximize() {
        if (window.visibility === Window.Maximized) {
            window.showNormal()
        } else {
            window.showMaximized()
        }
    }

    function isPlayingStation(filePath) {
        return !!player.currentTrack && player.currentTrack.format === "STREAM" && player.currentTrack.filePath === filePath
    }

    function toggleFavorite(filePath) {
        if (!filePath) return
        if (isPlayingStation(filePath)) {
            const known = radioFavoriteStations.concat(radioRecentStations, radioStations, radioCustomStations)
            return toggleRadioFavorite(known.find(station => station.streamUrl === filePath) || stationOf(player.currentTrack))
        }
        if (isFavorite(filePath)) return setFavorites([filePath], false)
        const favs = Object.assign({}, favoriteTracks)
        favs[normalizedPlaylistPath(filePath)] = true
        favoriteTracks = favs
        syncServerFavorite(filePath, true)
        const track = tracksForPaths([filePath])[0]
        if (track) services.loveTrack(track, true)
    }

    function loveAllFavorites() {
        const libraryTracks = library.playbackTracks()
        const favoritePaths = Object.keys(favoriteTracks)
        // A server song that isn't loaded, or is gone from its server, still counts as liked by its remembered
        // title and artist.
        const found = songsForPaths(favoritePaths)
        // Matched like the heart, so a different path case still counts.
        const liked = found.filter(track => !!track)
            .concat(libraryTracks.filter(track => isFavorite(track.filePath)))
        services.syncLikes(liked, libraryTracks, LikesSync.allServerFavoritesFound(favoritePaths, found,
                                                                               path => streaming.serverSongGone(path)))
    }

    function songsForPaths(paths) {
        return LikesSync.withRemembered(tracksForPaths(paths), paths, path => phoneRemote.likedServerSong(path))
    }

    function setFavorites(filePaths, favorite) {
        if (!favorite) {
            filePaths = LikesSync.withOtherLikedCopies(filePaths, songsForPaths(filePaths), playbackTracks(),
                                                       track => library.matchKey(track), isFavorite)
            // Liked copies on a server that's out of reach go too, so the unlike reaches the phone.
            filePaths = filePaths.concat(phoneRemote.hiddenLikedCopies(songsForPaths(filePaths))
                                         .filter(path => !filePaths.includes(path)))
        }
        // Read first, as unliking a server song that isn't loaded forgets its title and artist.
        const tracks = songsForPaths(filePaths)
        const favs = Object.assign({}, favoriteTracks)
        for (const filePath of filePaths) {
            delete favs[filePath]
            if (favorite) favs[normalizedPlaylistPath(filePath)] = true
            else delete favs[normalizedPlaylistPath(filePath)]
        }
        favoriteTracks = favs
        filePaths.forEach(filePath => syncServerFavorite(filePath, favorite))
        tracks.forEach(track => { if (track && track.filePath) services.loveTrack(track, favorite) })
    }

    function syncServerFavorite(filePath, favorite) {
        if (!isServerPath(filePath)) return
        saveUnsentServerUnlikes(LikesSync.withServerUnlike(unsentServerUnlikes, normalizedPlaylistPath(filePath), !favorite))
        streaming.setServerFavorite(filePath, favorite)
    }

    function saveUnsentServerUnlikes(unsent) {
        unsentServerUnlikes = unsent
        appSettings.setValue("stream/unsentUnlikes", JSON.stringify(unsent))
    }
    function forgetServerUnlikes(keys) {
        if (keys.length === 0) return
        let unsent = unsentServerUnlikes
        keys.forEach(key => unsent = LikesSync.withServerUnlike(unsent, key, false))
        saveUnsentServerUnlikes(unsent)
    }

    function isFavorite(filePath) {
        if (!filePath) return false
        if (isPlayingStation(filePath)) return isRadioFavorite(filePath)
        return !!(favoriteTracks[filePath] || favoriteTracks[normalizedPlaylistPath(filePath)])
    }

    function isRadioFavorite(streamUrl) {
        if (!streamUrl) return false
        return radioFavoriteStations.some(s => s.streamUrl === streamUrl)
    }

    function stationOf(track) {
        return {
            name: track.title,
            streamUrl: track.filePath,
            favicon: track.artworkUrl,
            country: track.artist,
            tags: track.album
        }
    }

    function savedStation(station) {
        return {
            id: station.id || "",
            name: station.name || "Radio Station",
            streamUrl: station.streamUrl,
            favicon: station.favicon || "",
            tags: station.tags || "",
            country: station.country || "",
            language: station.language || "",
            bitrate: station.bitrate || 0
        }
    }

    function toggleRadioFavorite(station) {
        if (!station || !station.streamUrl) return
        const favs = (radioFavoriteStations || []).slice()
        const idx = favs.findIndex(s => s.streamUrl === station.streamUrl)
        if (idx >= 0) {
            favs.splice(idx, 1)
        } else {
            favs.unshift(savedStation(station))
        }
        radioFavoriteStations = favs
        if (settingsInitialized) appSettings.setValue("radio/favorites", JSON.stringify(favs))
    }

    function recordRadioRecent(station) {
        if (!station || !station.streamUrl) return
        const recents = (radioRecentStations || []).slice()
        const idx = recents.findIndex(s => s.streamUrl === station.streamUrl)
        if (idx >= 0) recents.splice(idx, 1)
        recents.unshift(savedStation(station))
        if (recents.length > 30) recents.length = 30
        radioRecentStations = recents
        if (settingsInitialized) appSettings.setValue("radio/recents", JSON.stringify(recents))
    }

    function isRadioCustom(streamUrl) {
        if (!streamUrl) return false
        return radioCustomStations.some(s => s.streamUrl === streamUrl)
    }

    function addCustomRadioStation(station) {
        if (!station || !station.streamUrl) return
        const custom = (radioCustomStations || []).slice()
        const idx = custom.findIndex(s => s.streamUrl === station.streamUrl)
        const entry = {
            id: station.id || ("custom-" + Date.now()),
            name: station.name || "Custom Stream",
            streamUrl: station.streamUrl,
            favicon: station.favicon || "",
            tags: station.tags || qsTr("Custom"),
            country: station.country || qsTr("Direct Stream"),
            language: station.language || "",
            bitrate: station.bitrate || 0
        }
        if (idx >= 0) custom[idx] = entry
        else custom.unshift(entry)
        radioCustomStations = custom
        if (settingsInitialized) appSettings.setValue("radio/customStations", JSON.stringify(custom))
    }

    function removeCustomRadioStation(streamUrl) {
        const index = (radioCustomStations || []).findIndex(s => s.streamUrl === streamUrl)
        if (!streamUrl || index < 0) return
        const removed = radioCustomStations[index]
        const keep = stations => {
            radioCustomStations = stations
            if (settingsInitialized) appSettings.setValue("radio/customStations", JSON.stringify(stations))
        }
        keep(radioCustomStations.filter(s => s.streamUrl !== streamUrl))
        showUndoable(qsTr("Deleted %1").arg(removed.name || qsTr("Live Station")), () => {
            if (radioCustomStations.some(s => s.streamUrl === streamUrl)) return
            const restored = radioCustomStations.slice()
            restored.splice(index, 0, removed)
            keep(restored)
        })
    }

    function toggleRepeat() {
        repeatMode = (repeatMode + 1) % 3
    }

    function parseLrc(rawLyrics) {
        return LyricsText.parseLrc(rawLyrics, lyricsSyncOffsetMs)
    }

    property bool lyricsTapSyncing: false
    property var lyricsTapStamps: []

    function startLyricsTapSync() {
        lyricsTapStamps = []
        lyricsTapSyncing = true
        if (!player.isPlaying) player.play()
    }

    function stampLyricLine() {
        const stamps = lyricsTapStamps.concat([player.position])
        if (stamps.length < parsedLyrics.length) {
            lyricsTapStamps = stamps
            return
        }
        lyricsTapSyncing = false
        library.updateEachTrackMetadata([{ filePath: player.currentTrack.filePath, lyrics: LyricsText.toLrc(parsedLyrics, stamps) }],
                                        (failed, changed) => changed.forEach(track => player.updateCurrentTrackMetadata(track)))
    }

    function lyricsSyncKey(track) {
        return "lyrics/sync/" + encodeURIComponent((track && track.filePath) || "")
    }

    function buildLyricDisplayItems(lines) {
        if (!lines || lines.length === 0) return []
        if (lines[0].timeMs < 0) return lines.map((line, i) => ({ type: "line", lineIndex: i, startMs: -1, text: line.text }))
        const items = []
        if (lines[0].timeMs >= 4500) items.push({ type: "gap", startMs: 0, endMs: lines[0].timeMs - 150 })
        for (let i = 0; i < lines.length; ++i) {
            const line = lines[i]
            const next = lines[i + 1]
            items.push({ type: "line", lineIndex: i, startMs: line.timeMs, text: line.text })
            const words = String(line.text || "").trim().split(/\s+/).filter(word => word.length > 0).length
            // A generous guess: a pause shown while singing is worse than one shown late.
            const vocalMs = line.restMs !== undefined ? line.restMs - line.timeMs
                                                      : Math.min(8000, Math.max(2500, words * 500 + 1000))
            if (next && next.timeMs - line.timeMs >= vocalMs + 5000) {
                const gapStart = line.timeMs + vocalMs
                const gapEnd = next.timeMs - 150
                if (gapEnd - gapStart >= 4000) items.push({ type: "gap", startMs: gapStart, endMs: gapEnd })
            } else if (!next && player.duration > 0) {
                const gapStart = line.timeMs + vocalMs
                const gapEnd = player.duration - 500
                if (gapEnd - gapStart >= 6000) items.push({ type: "gap", startMs: gapStart, endMs: gapEnd })
            }
        }
        items.forEach((item, i) => {
            if (item.type === "line") item.endMs = i + 1 < items.length ? items[i + 1].startMs : item.startMs + 4000
        })
        return items
    }

    function updateActiveLyric() {
        if (!parsedLyrics || parsedLyrics.length === 0) {
            activeLyricIndex = -1
            activeLyricDisplayIndex = -1
            return
        }
        if (parsedLyrics[0].timeMs < 0) {
            activeLyricIndex = -1
            activeLyricDisplayIndex = -1
            return
        }

        const pos = player.position
        let idx = -1
        for (let i = 0; i < parsedLyrics.length; i++) {
            if (pos >= parsedLyrics[i].timeMs) {
                idx = i
            } else {
                break
            }
        }
        activeLyricIndex = idx
        let displayIndex = -1
        for (let i = 0; i < lyricDisplayItems.length; ++i) {
            if (pos >= lyricDisplayItems[i].startMs) displayIndex = i
            else break
        }
        activeLyricDisplayIndex = displayIndex
    }

    function applyLyrics(lyrics, provider) {
        player.setCurrentLyrics(lyrics || "")
        if (lyricsSelectionCallback) {
            const callback = lyricsSelectionCallback
            lyricsSelectionCallback = null
            callback(lyrics || "")
        }
        lyricsProvider = provider || ""
        parsedLyrics = parseLrc(lyrics || "")
        activeLyricIndex = -1
        activeLyricDisplayIndex = -1
        updateActiveLyric()
    }

    function loadLyricsForTrack(track) {
        lyricsSyncOffsetMs = appSettings.value(lyricsSyncKey(track), 0)
        // Hand-picked first, so a pick isn't undone by embedded lyrics.
        const chosen = services.chosenLyrics(track.title || track.fileName || "", track.artist || "", track.album || "")
        if (chosen.text) {
            applyLyrics(chosen.text, chosen.provider)
            return
        }
        const local = services.localLyricsFor(track.filePath)
        const embedded = track.lyrics || ("lyrics" in track ? "" : player.getLyrics(track.filePath))
        if (preferLocalLyrics && local && local.trim().length) {
            applyLyrics(local, "Local file")
        } else if (embedded && embedded.trim().length) {
            applyLyrics(embedded, "Embedded metadata")
        } else if (!preferLocalLyrics && local && local.trim().length) {
            applyLyrics(local, "Local file")
        } else if (!offlineBlackout && (track.source === "jellyfin" || track.source === "subsonic") && track.remoteId) {
            applyLyrics("", "")
            streaming.fetchServerLyrics(track.filePath, track.remoteId)
        } else if (!offlineBlackout && svcLrclib) {
            applyLyrics("", "")
            services.fetchLyrics(track.title || track.fileName || "", track.artist || "", track.album || "", track.durationSeconds || 0)
        } else {
            applyLyrics("", "")
        }
    }

    function searchLyricsOnline() {
        if (offlineBlackout || !svcLrclib) {
            lyricSearchLoading = false
            return
        }
        const query = lyricSearchQuery.trim()
        if (!query) return
        lyricSearchLoading = true
        lyricSearchResults = []
        const currentTitle = String(player.currentTrack.title || player.currentTrack.fileName || "").trim().toLowerCase()
        services.searchLyrics(query, query.toLowerCase() === currentTitle ? (player.currentTrack.artist || "") : "")
    }

    function openLyricsSearch(onSelected) {
        lyricsSelectionCallback = onSelected || null
        lyricSearchOpen = true
        lyricCustomEditorOpen = false
        lyricCustomText = ""
        lyricSearchQuery = player.currentTrack.title || player.currentTrack.fileName || ""
        searchLyricsOnline()
    }

    function openCoverSearch(album, artist, filePath) {
        coverSearchPopup.openFor(album, artist, filePath)
    }

    function openBatchMetadataEditor() {
        metadataDialog.openForMany(selectedTracks())
    }

    function openTrackMetadataEditor(track) {
        if (track && track.filePath) metadataDialog.openFor(track)
    }

    function openAudioDetails() {
        audioDetailsSheet.open()
    }

    function openTrackActionSheet(targetTrack) {
        const t = targetTrack || player.currentTrack
        if (t && trackActionSheet) trackActionSheet.openFor(t)
    }

    onNowPlayingOpenChanged: {
        if (nowPlayingOpen) {
            parsedLyrics = parseLrc(player.currentLyrics)
            updateActiveLyric()
        } else {
            // Rows built while open are kept for next time.
            queueRowsPrimed = true
            lyricsTapSyncing = false
        }
    }

    onCatalogDetailOpenChanged: {
        if (!catalogDetailOpen) {
            catalogDetailTracks = []
            catalogDetailHeroTrack = ({})
            catalogDetailHistory = []
        }
    }

    onNowPlayingModeChanged: {
        if (settingsInitialized) appSettings.setValue("player/nowPlayingMode", nowPlayingMode)
        if (nowPlayingMode === "lyrics") {
            parsedLyrics = parseLrc(player.currentLyrics)
            updateActiveLyric()
        } else {
            lyricsTapSyncing = false
        }
    }

    property int currentHour: new Date().getHours()
    Timer {
        interval: 60 * 1000
        repeat: true
        running: window.visible
        triggeredOnStart: true
        onTriggered: currentHour = new Date().getHours()
    }

    function getDynamicGreeting() {
        const hour = currentHour
        if (hour >= 4 && hour < 7) return qsTr("Early dawn")
        if (hour >= 7 && hour < 11) return qsTr("Good morning")
        if (hour >= 11 && hour < 14) return qsTr("Midday groove")
        if (hour >= 14 && hour < 17) return qsTr("Afternoon flow")
        if (hour >= 17 && hour < 20) return qsTr("Good evening")
        if (hour >= 20 && hour < 23) return qsTr("Night listening")
        return qsTr("Midnight vibes")
    }

    function getDynamicGreetingSubtitle() {
        const hour = currentHour
        if (hour >= 4 && hour < 7) return qsTr("Quiet hours and mellow tunes")
        if (hour >= 7 && hour < 11) return qsTr("Start your day with high-fidelity sound")
        if (hour >= 11 && hour < 14) return qsTr("Your midday listening session")
        if (hour >= 14 && hour < 17) return qsTr("Focus mode and soundtrack for work")
        if (hour >= 17 && hour < 20) return qsTr("Unwind with your favorite albums")
        if (hour >= 20 && hour < 23) return qsTr("Evening warmth and deep cuts")
        return qsTr("Late night tracks in rotation")
    }

    readonly property string greeting: getDynamicGreeting()
    readonly property string greetingSubtitle: getDynamicGreetingSubtitle()

    property var spotlightTrack: null
    property var quickPicks: []
    property var heavyRotation: []
    property var recentlyPlayed: []
    property var recentlyAdded: []
    property var forgottenFavs: []
    property var onThisDay: []
    property date onThisDayDate: new Date()
    property int artistCount: 0
    property int albumCount: 0
    property var artists: []
    property var albums: []
    property var artistsRotation: []
    property var albumsRotation: []
    property var genreGroups: []
    property var folderGroups: []

    function refreshHomeRecommendations() {
        const home = library.homeRecommendations(playCounts, seenAt, favoriteTracks, playbackHistory)
        spotlightTrack = home.spotlight.filePath ? home.spotlight : null
        quickPicks = home.quickPicks
        heavyRotation = home.heavyRotation
        recentlyPlayed = home.recentlyPlayed
        recentlyAdded = home.recentlyAdded
        forgottenFavs = home.forgottenFavs
        refreshOnThisDay()
    }

    function refreshOnThisDay() {
        onThisDayDate = new Date()
        onThisDay = library.onThisDay(onThisDayDate.getTime())
    }

    // Only activity rows update, so picks don't reshuffle; rows are replaced only on change, as a new model rebuilds every card.
    function refreshHomeActivity() {
        const home = library.homeRecommendations(playCounts, seenAt, favoriteTracks, playbackHistory)
        const changed = (current, next) => current.length !== next.length
            || next.some((track, i) => track.filePath !== current[i].filePath)
        if (changed(heavyRotation, home.heavyRotation)) heavyRotation = home.heavyRotation
        if (changed(recentlyPlayed, home.recentlyPlayed)) recentlyPlayed = home.recentlyPlayed
        if (changed(forgottenFavs, home.forgottenFavs)) forgottenFavs = home.forgottenFavs
    }

    property int homePickedTrackCount: -1

    function refreshHomePicks() {
        const fresh = tracks => tracksForPaths(tracks.map(track => track.filePath)).filter(track => !!track)
        quickPicks = fresh(quickPicks)
        recentlyAdded = fresh(recentlyAdded)
        heavyRotation = fresh(heavyRotation)
        recentlyPlayed = fresh(recentlyPlayed)
        forgottenFavs = fresh(forgottenFavs)
        refreshOnThisDay()
        if (spotlightTrack) spotlightTrack = fresh([spotlightTrack])[0] || null
    }

    function refreshLibraryState() {
        const groups = library.catalogGroups()
        refreshHomeGroups(groups)
        if (page === "library") refreshLibraryGroups(groups)
        else clearLibraryGroups()
        if (library.trackCount !== homePickedTrackCount) {
            homePickedTrackCount = library.trackCount
            refreshHomeRecommendations()
        } else {
            refreshHomeActivity()
            refreshHomePicks()
        }
        restoreLastPlayedTrack()
        restorePlaybackQueue()
        restorePlaybackHistory()
    }

    function splitArtists(raw) {
        if (!raw) return ["Unknown Artist"]
        const parts = String(raw).split(/\s*(?:[,&;/]|(?:\b(?:feat|ft)\b\.?)|\bfeaturing\b)\s*/i)
            .map(s => s.trim())
            .filter(s => s.length > 0)
        return parts.length ? parts : [String(raw).trim()]
    }

    // The controller classifies letters in every script, which QML regex can't.
    function compareSortKey(a, b) {
        return library.compareNames(String(a || ""), String(b || ""))
    }

    // Albums missing the value go last both ways.
    function compareAlbums(a, b, field, ascending) {
        if (!a[field] || !b[field]) return (a[field] ? 0 : 1) - (b[field] ? 0 : 1)
        return ascending ? a[field] - b[field] : b[field] - a[field]
    }

    function refreshHomeGroups(groups) {
        const artistGroups = groups.artists || []
        const albumGroups = groups.albums || []
        artistCount = artistGroups.length
        albumCount = albumGroups.length
        artistsRotation = artistGroups.slice().sort((a, b) => (b.count - a.count) || (a.rank - b.rank)).slice(0, 12)
        albumsRotation = albumGroups.slice().sort((a, b) => (b.count - a.count) || (a.rank - b.rank)).slice(0, 12)
    }

    function refreshLibraryGroups(groups) {
        artists = groups.artists || []
        albums = groups.albums || []
        genreGroups = groups.genres || []
        folderGroups = groups.folders || []
    }

    function refreshVisibleLibraryGroups() {
        if (page === "library") refreshLibraryGroups(library.catalogGroups())
    }

    function clearLibraryGroups() {
        artists = []
        albums = []
        genreGroups = []
        folderGroups = []
    }

    function groupTracks(mode, groups) {
        const pool = availableTracks()
        return groups.reduce((tracks, group) => tracks.concat(filterCatalogDetailTracks(mode, group.name, group.track, pool)), [])
    }

    function filterCatalogDetailTracks(mode, title, heroTrack, pool) {
        if (mode === "playlist") return playlistTracks(title)
        const trackPool = pool || ((heroTrack && heroTrack.remoteId) ? playbackTracks() : availableTracks())
        const normTitle = (title || "").trim().toLowerCase()
        // Library albums are told apart by more than their title; an open album page holds its album's key.
        const albumKey = mode !== "album" || (heroTrack && heroTrack.remoteId) ? ""
            : String(title).includes("\u001f") ? title : library.albumKey(heroTrack || {})
        const result = albumKey ? Array.from(library.albumTracks(albumKey)) : trackPool.filter(track => {
            if (!track) return false
            if (mode === "artist") {
                const artists = splitArtists(track.artist || "").map(a => a.trim().toLowerCase())
                const rawArtist = (track.artist || "").trim().toLowerCase()
                return artists.includes(normTitle) || rawArtist === normTitle
            }
            if (mode === "genre") {
                const rawGenre = (track.genre || "").trim().toLowerCase()
                return rawGenre === normTitle || (!rawGenre && normTitle === "soundtrack")
            }
            if (mode === "folder") {
                const p = (track.filePath || "").replace(/\\/g, "/")
                const slash = p.lastIndexOf('/')
                const folderPath = slash < 0 ? "Music" : p.substring(0, slash)
                const folderName = folderPath.split('/').pop() || "Music"
                return folderName === title || folderPath === title
            }
            return (track.album || "Unknown Album") === title
        })
        if (mode === "album") {
            result.sort((a, b) => (a.discNumber || 1) - (b.discNumber || 1)
                || (a.trackNumber || 9999) - (b.trackNumber || 9999)
                || compareSortKey(a.title || a.fileName, b.title || b.fileName))
        }
        return result
    }

    function openCatalogDetail(mode, title, heroTrack, key) {
        nowPlayingOpen = false
        if (catalogDetailOpen) {
            catalogDetailHistory = catalogDetailHistory.concat([{
                mode: catalogDetailMode,
                title: catalogDetailTitle,
                key: catalogDetailKey,
                heroTrack: catalogDetailHeroTrack
            }])
        }
        catalogDetailMode = mode
        catalogDetailTitle = title
        catalogDetailKey = key || (mode === "album" && heroTrack && !heroTrack.remoteId && library.albumKey(heroTrack)) || title
        catalogDetailHeroTrack = heroTrack
        catalogDetailTracks = filterCatalogDetailTracks(mode, catalogDetailKey, heroTrack)
        catalogDetailOpen = true
    }
    function closeCatalogDetail() {
        if (catalogDetailHistory.length) {
            const previous = catalogDetailHistory[catalogDetailHistory.length - 1]
            catalogDetailHistory = catalogDetailHistory.slice(0, -1)
            openCatalogDetail(previous.mode, previous.title, previous.heroTrack, previous.key)
            catalogDetailHistory = catalogDetailHistory.slice(0, -1)
            return
        }
        catalogDetailOpen = false
    }

    function dockClicked(button) {
        if (phoneInDock) {
            nowPlayingOpen = !nowPlayingOpen
        } else if (button === Qt.RightButton) {
            if (player.currentTrack.filePath) dockTrackMenu.popup()
        } else if (player.currentTrack.filePath) {
            nowPlayingOpen = !nowPlayingOpen
        } else if (library.trackCount > 0) {
            playTrack(library.firstPlayableTrack())
        }
    }

    function playTrack(track) {
        if (!track) return
        if (track.format === "STREAM") {
            startPlayback([track], 0, false)
            return
        }
        const source = track.remoteId
            ? (streaming.remoteTracks || []).filter(candidate => candidate.source === track.source)
            : availableTracks()
        const index = source.findIndex(candidate => candidate.filePath === track.filePath)
        startPlayback(source, index >= 0 ? index : 0, player.shuffleEnabled)
    }

    // An even shuffle often repeats an artist; each artist's songs are spread evenly with jitter.
    function shuffledTracks(source) {
        const shuffle = list => {
            for (let i = list.length - 1; i > 0; --i) {
                const j = Math.floor(Math.random() * (i + 1))
                const item = list[i]
                list[i] = list[j]
                list[j] = item
            }
            return list
        }
        // No prototype, as an artist can be named "constructor".
        const byArtist = Object.create(null)
        source.forEach(track => {
            const artist = splitArtists(track.artist || "")[0].toLowerCase()
            if (!byArtist[artist]) byArtist[artist] = []
            byArtist[artist].push(track)
        })
        const placed = []
        Object.keys(byArtist).forEach(artist => {
            const songs = shuffle(byArtist[artist])
            const step = 1 / songs.length
            const start = Math.random() * step
            songs.forEach((track, i) => placed.push({ track: track, at: start + i * step + (Math.random() - 0.5) * step * 0.2 }))
        })
        placed.sort((a, b) => a.at - b.at)
        return placed.map(entry => entry.track)
    }

    function startPlayback(source, startIndex, shuffle) {
        if (!source || source.length === 0) return false
        player.setShuffleEnabled(!!shuffle)
        const requested = source[Math.max(0, Math.min(startIndex, source.length - 1))]
        // Of copies, the one picked plays, such as a server's over a local file.
        const requestedIdentity = trackIdentity(requested)
        const queue = uniqueTracks(source.map(track => trackIdentity(track) === requestedIdentity ? requested : track))
        if (!queue.length) return false
        const index = Math.max(0, queue.findIndex(track => trackIdentity(track) === trackIdentity(requested)))
        autoplayPicks = ({})
        similarRequestedFor = ""
        originalPlaybackQueue = queue.slice()
        playbackQueue = shuffle
            ? [queue[index]].concat(shuffledTracks(queue.filter((_, candidateIndex) => candidateIndex !== index)))
            : queue.slice()
        const started = playQueuedTrack(playbackQueue[shuffle ? 0 : index])
        // The mix takes it up again after starting its songs.
        if (started) instantMixSeed = null
        return started
    }

    property var queueElsewhere: null
    property var answeredServerQueues: ({})
    // A restored queue isn't saved until played, so it can't replace another device's.
    property bool playedSinceLaunch: false

    function saveServerQueue() {
        const current = player.currentTrack
        if (!playedSinceLaunch || !current || !String(current.filePath || "").startsWith("subsonic:")) return
        const queue = activePlaybackQueue()
        const index = currentQueueIndex(queue)
        const paths = (index >= 0 ? queue.slice(index) : [current]).map(track => track.filePath)
        streaming.saveServerQueue(paths, current.filePath, player.position)
    }

    function continueQueueElsewhere() {
        const offer = queueElsewhere
        queueElsewhere = null
        if (!offer) return
        // A song that can't start leaves the previous loaded, which mustn't jump.
        startsAtGivenPosition = offer.positionMs >= 0
        const started = startPlayback(offer.tracks, offer.index)
        startsAtGivenPosition = false
        if (started && offer.positionMs > 0) player.seek(offer.positionMs)
    }

    Timer {
        interval: 30000
        repeat: true
        running: player.isPlaying && !!player.currentTrack && String(player.currentTrack.filePath || "").startsWith("subsonic:")
        onTriggered: window.saveServerQueue()
    }

    Connections {
        target: streaming
        function onServerQueueFound(filePaths, currentPath, positionMs, from) {
            const key = [from, currentPath, positionMs].join("|")
            if (window.answeredServerQueues[key]) return
            const tracks = window.tracksForPaths(filePaths).filter(track => !!track)
            const index = tracks.findIndex(track => track.filePath === currentPath)
            if (index < 0 || (player.isPlaying && player.currentTrack && player.currentTrack.filePath === currentPath)) return
            window.answeredServerQueues[key] = true
            window.queueElsewhere = { from: from, tracks: tracks, index: index, positionMs: positionMs }
        }
    }

    function continueHandoff(tracks, index, positionMs, playing) {
        const byKey = {}
        availableTracks().forEach(track => {
            const key = library.matchKey(track)
            if (!byKey[key]) byKey[key] = track
        })
        const queue = []
        let start = -1
        tracks.forEach((track, i) => {
            const match = byKey[library.matchKey(track)]
            if (!match) return
            if (i === index) start = queue.length
            queue.push(match)
        })
        if (start < 0) return
        startsAtGivenPosition = positionMs >= 0
        const started = startPlayback(queue, start)
        startsAtGivenPosition = false
        if (!started) return
        if (positionMs > 0) player.seek(positionMs)
        if (!playing) player.pause()
    }

    function shufflePlayback(source) {
        const songs = uniqueTracks(source)
        const reachable = songs.filter(track => !library.isOnMissingFolder(track.filePath))
        const queue = reachable.length ? reachable : songs
        if (!queue.length) return
        startPlayback(queue, Math.floor(Math.random() * queue.length), true)
    }

    function startRadioPlayback(source, startIndex, originalStation) {
        if (!source || source.length === 0) return
        player.setShuffleEnabled(false)
        const queue = uniqueTracks(source)
        if (!queue.length) return
        const index = Math.max(0, Math.min(startIndex, queue.length - 1))
        originalRadioPlaybackQueue = queue.slice()
        radioPlaybackQueue = queue.slice()
        const activeTrack = radioPlaybackQueue[index]
        if (activeTrack) {
            recordRadioRecent(originalStation || stationOf(activeTrack))
        }
        playQueuedTrack(activeTrack)
    }

    function activePlaybackQueue() {
        if (player.currentTrack && player.currentTrack.format === "STREAM") return radioPlaybackQueue
        return playbackQueue.length ? playbackQueue : uniqueTracks(availableTracks())
    }

    function partySongsWaiting() {
        if (activePlaybackQueue() !== playbackQueue) return []
        const start = currentQueueIndex(playbackQueue) + 1
        return playbackQueue.slice(start).map((track, offset) => ({ index: start + offset, filePath: track.filePath, guest: track.partyGuest }))
            .filter(entry => entry.guest)
    }

    function remoteUpNext(count) {
        const queue = activePlaybackQueue()
        const start = currentQueueIndex(queue) + 1
        return queue.slice(start, start + count).map((track, offset) => ({
            index: start + offset,
            title: track.title || track.fileName || "",
            artist: track.artist || "",
            durationMs: (track.durationSeconds || 0) * 1000,
            filePath: track.filePath || "",
            artworkUrl: track.artworkUrl || ""
        }))
    }

    // Building it from the library takes tens of milliseconds.
    function currentQueueIndex(queue = activePlaybackQueue()) {
        const filePath = player.currentTrack ? player.currentTrack.filePath : ""
        return queue.findIndex(track => track.filePath === filePath)
    }

    function playQueuedTrack(track, retry = false) {
        if (!track) return false
        if (library.isOnMissingFolder(track.filePath)) {
            playlistStatus = qsTr("The drive with this song isn't connected")
            return false
        }
        if (!player.currentTrack || player.currentTrack.filePath !== track.filePath)
            finishHistoryTracking()
        if (!retry) {
            lastHandledTrack = null
            addressRetryPath = ""
        }
        playbackPending = true
        if (!player.playTrack(track)) {
            playbackPending = false
            playerStateDirty = true
            return false
        }
        loadLyricsForTrack(track)
        queueRevision++
        return true
    }

    // A server song that failed waits for the address check and is tried once more before it's skipped.
    property string addressRetryPath: ""
    property bool awaitingAddress: false
    onPlaybackPendingChanged: if (!playbackPending) awaitingAddress = false

    function waitForServerAddress() {
        if (!player.currentTrack || player.currentTrack.filePath !== addressRetryPath) return
        playbackPending = true
        awaitingAddress = true
        playlistStatus = ""
        streaming.tryOtherAddress(addressRetryPath)
    }

    // Cleared only when nothing else starts, so the phone doesn't take the dock between songs.
    function skipFailedTrack() {
        addressRetryPath = ""
        const revision = queueRevision
        playNext()
        if (queueRevision === revision)
            playbackPending = false
    }

    Connections {
        target: streaming
        function onRemoteArtChanged() {
            if (!noticeAwaitingCover || streaming.isRemoteArtworkLoading(noticeAwaitingCover)) return
            const isCurrent = player.currentTrack && player.currentTrack.filePath === noticeAwaitingCover
            noticeAwaitingCover = ""
            if (isCurrent) showSongNotice()
        }
        function onAddressChecked(protocol, answered) {
            const track = player.currentTrack
            if (!awaitingAddress || !track || track.filePath !== addressRetryPath || !addressRetryPath.startsWith(protocol + ":")) return
            awaitingAddress = false
            if (answered) {
                const position = player.position
                playQueuedTrack(track, true)
                if (position > 0) player.seek(position)
                return
            }
            playlistStatus = qsTr("Couldn't play %1").arg(track.title || "")
            skipFailedTrack()
        }
    }

    function wantsSongNotice() {
        const isHiddenOrMinimized = !window.active || window.visibility === Window.Hidden || window.visibility === Window.Minimized
        return nowPlayingNotifications === "always" || (nowPlayingNotifications === "minimized" && isHiddenOrMinimized)
    }

    function showSongNotice() {
        if (!wantsSongNotice()) return
        const track = player.currentTrack
        const cover = track.artworkUrl || streaming.remoteArtwork(track.filePath)
        if (!cover && streaming.isRemoteArtworkLoading(track.filePath)) {
            noticeAwaitingCover = track.filePath
            return
        }
        const canLike = track.format !== "STREAM" && !isFavorite(track.filePath)
        tray.showNowPlaying(track.title, track.artist || "", track.album === "Unknown Album" ? "" : track.album || "",
                            cover, canLike ? track.filePath : "")
    }

    function playFromQueue(track) {
        if (!track || !track.filePath) return
        playQueuedTrack(track)
    }

    function removeQueuedTrack(track) {
        if (!track || !track.filePath) return
        const queue = activePlaybackQueue()
        const index = queue.findIndex(candidate => trackIdentity(candidate) === trackIdentity(track))
        if (index < 0 || index <= currentQueueIndex(queue)) return
        const radio = player.currentTrack && player.currentTrack.format === "STREAM"
        const original = radio ? originalRadioPlaybackQueue : originalPlaybackQueue
        const originalIndex = original.findIndex(candidate => trackIdentity(candidate) === trackIdentity(track))
        const nextQueue = queue.slice()
        nextQueue.splice(index, 1)
        const nextOriginal = original.filter(candidate => trackIdentity(candidate) !== trackIdentity(track))
        if (radio) {
            radioPlaybackQueue = nextQueue
            originalRadioPlaybackQueue = nextOriginal
        } else {
            playbackQueue = nextQueue
            originalPlaybackQueue = nextOriginal
        }
        queueRevision++
        showUndoable(qsTr("Removed %1 from the queue").arg(track.title || track.fileName),
                     () => restoreQueuedTrack(track, radio, nextQueue, index, originalIndex))
    }

    // Any later change replaces the queue array, leaving nothing to restore into.
    function restoreQueuedTrack(track, radio, queueAfterRemoval, index, originalIndex) {
        const queue = radio ? radioPlaybackQueue : playbackQueue
        if (queue !== queueAfterRemoval) return
        const nextQueue = queue.slice()
        nextQueue.splice(index, 0, track)
        const nextOriginal = (radio ? originalRadioPlaybackQueue : originalPlaybackQueue).slice()
        if (originalIndex >= 0) nextOriginal.splice(originalIndex, 0, track)
        if (radio) {
            radioPlaybackQueue = nextQueue
            originalRadioPlaybackQueue = nextOriginal
        } else {
            playbackQueue = nextQueue
            originalPlaybackQueue = nextOriginal
        }
        queueRevision++
    }

    function moveQueuedTrackNext(track) {
        if (!track || !track.filePath) return
        const queue = activePlaybackQueue()
        const currentIndex = currentQueueIndex(queue)
        const index = queue.findIndex(candidate => trackIdentity(candidate) === trackIdentity(track))
        if (index < 0 || index <= currentIndex + 1) return
        const nextQueue = queue.slice()
        nextQueue.splice(index, 1)
        nextQueue.splice(currentIndex + 1, 0, track)
        if (player.currentTrack && player.currentTrack.format === "STREAM") radioPlaybackQueue = nextQueue
        else {
            playbackQueue = nextQueue
            originalPlaybackQueue = QueueOrder.withNext(originalPlaybackQueue, player.currentTrack, [track], trackIdentity)
            markChosen([track])
        }
        queueRevision++
    }

    function reorderQueuedTrack(sourceTrack, targetTrack, sourceIndex, targetIndex) {
        if (!sourceTrack || !targetTrack) return
        const queue = activePlaybackQueue()
        const currentIndex = currentQueueIndex(queue)
        // Trusted only if it still holds the same song.
        const placeOf = (track, index) => {
            const identity = trackIdentity(track)
            if (index !== undefined && index >= 0 && queue[index] && trackIdentity(queue[index]) === identity) return index
            return queue.findIndex(candidate => trackIdentity(candidate) === identity)
        }
        const fromIdx = placeOf(sourceTrack, sourceIndex)
        const toIdx = placeOf(targetTrack, targetIndex)
        if (fromIdx < 0 || toIdx < 0 || fromIdx === toIdx || fromIdx <= currentIndex || toIdx <= currentIndex) return
        const nextQueue = queue.slice()
        const [moved] = nextQueue.splice(fromIdx, 1)
        nextQueue.splice(toIdx, 0, moved)
        if (player.currentTrack && player.currentTrack.format === "STREAM") radioPlaybackQueue = nextQueue
        else {
            playbackQueue = nextQueue
            // Unshuffled, the order on screen is what shuffle-off returns to.
            if (!player.shuffleEnabled) originalPlaybackQueue = nextQueue
            markChosen([moved])
        }
        queueRevision++
    }

    function toggleQueueShuffle() {
        const radioQueue = player.currentTrack && player.currentTrack.format === "STREAM"
        const queue = activePlaybackQueue()
        if (queue.length < 2) return
        const currentIndex = currentQueueIndex(queue)
        player.toggleShuffle()
        if (currentIndex < 0) return

        if (player.shuffleEnabled) {
            // The whole list, so songs before the current one still play.
            const shuffled = [queue[currentIndex]].concat(shuffledTracks(queue.filter((_, index) => index !== currentIndex)))
            if (radioQueue) radioPlaybackQueue = shuffled
            else playbackQueue = shuffled
        } else if (radioQueue) {
            radioPlaybackQueue = QueueOrder.unshuffled(queue, currentIndex, originalRadioPlaybackQueue, trackIdentity)
        } else {
            playbackQueue = QueueOrder.unshuffled(queue, currentIndex, originalPlaybackQueue, trackIdentity)
        }
        queueRevision++
    }

    function playNext() {
        const queue = activePlaybackQueue()
        if (!queue.length) return
        const currentIndex = currentQueueIndex(queue)
        // Skips songs that can't open, such as from a server signed out of.
        if (queue.slice(currentIndex + 1).some(track => playQueuedTrack(track))) return
        if (currentIndex >= 0 && repeatMode === 1) {
            queue.slice(0, currentIndex + 1).some(track => playQueuedTrack(track))
        } else if (currentIndex >= 0 && player.currentTrack && player.currentTrack.format !== "STREAM" && (autoplayEnabled || instantMixSeed)
                   && library.trackCount > 0) {
            continueWithSimilar()
        }
    }

    // So playing anything else ends it.
    property var instantMixSeed: null
    property var instantMixPaths: ({})
    property var instantMixSoundsAlike: ({})
    property int instantMixQueueRevision: 0

    function startInstantMix(track) {
        if (!track || !track.filePath || track.format === "STREAM") return
        const songs = [track].concat(library.similarTracks([track], [], [], 25, favoriteTracks, track,
                                                           streaming.remoteTracks, {}, autoplayEverySource))
        if (!startPlayback(songs, 0, false)) {
            playlistStatus = qsTr("Couldn't start the Instant Mix")
            return
        }
        const paths = {}
        songs.forEach(song => paths[song.filePath] = true)
        instantMixPaths = paths
        instantMixSeed = track
        instantMixSoundsAlike = ({})
        instantMixQueueRevision = queueRevision
        streaming.fetchSoundsAlike(track.filePath)
        playlistStatus = qsTr("Instant Mix from %1").arg(track.title || track.fileName)
    }

    function continueWithSimilar() {
        if (appendAutoplayPicks(library.similarTracks(...similarArguments())))
            playbackQueue.slice(currentQueueIndex(playbackQueue) + 1).some(track => playQueuedTrack(track))
        else if (!instantMixSeed && (autoplayEverySource || !isServerPath(player.currentTrack.filePath))) shuffleAll()
    }

    // Songs autoplay added to this queue, by identity.
    property var autoplayPicks: ({})
    property string similarRequestedFor: ""

    function similarArguments() {
        const index = Math.max(0, currentQueueIndex(playbackQueue))
        const current = player.currentTrack
        const paths = tracks => tracks.map(track => track.filePath)
        const heard = paths(playbackQueue.slice(0, index))
        // Only songs heard in this queue count, so a new one sets its own mood.
        const inQueue = new Set(heard)
        const recent = playbackHistory.filter(track => inQueue.has(track.filePath)).slice(0, 4)
        return [instantMixSeed ? [instantMixSeed] : [current].concat(recent),
                [current.filePath].concat(paths(playbackQueue.slice(index))), heard.concat(paths(playbackHistory)), 20,
                favoriteTracks, playbackQueue[playbackQueue.length - 1] || current, streaming.remoteTracks,
                instantMixSeed ? instantMixSoundsAlike : ({}), autoplayEverySource]
    }

    function queueRunsLow() {
        const track = player.currentTrack
        if (!playedSinceLaunch || repeatMode !== 0 || !(autoplayEnabled || instantMixSeed) || !track || !track.filePath
                || track.format === "STREAM") return false
        const index = currentQueueIndex(playbackQueue)
        return index >= 0 && playbackQueue.length - index - 1 <= 5
    }

    function topUpQueue() {
        if (similarRequestedFor || !queueRunsLow()) return
        similarRequestedFor = player.currentTrack.filePath
        library.findSimilarTracks(...similarArguments())
    }

    function appendAutoplayPicks(tracks) {
        const added = addToQueueEnd(tracks, {})
        const picks = Object.assign({}, autoplayPicks)
        added.forEach(track => picks[trackIdentity(track)] = true)
        autoplayPicks = picks
        if (instantMixSeed) added.forEach(track => instantMixPaths[track.filePath] = true)
        return added.length > 0
    }

    function playPrevious() {
        if (player.position > 3000) {
            player.seek(0)
            return
        }
        const queue = activePlaybackQueue()
        const currentIndex = currentQueueIndex(queue)
        if (currentIndex > 0) playQueuedTrack(queue[currentIndex - 1])
        else player.seek(0)
    }

    function playOrPause() {
        if (!player.currentTrack.filePath && library.trackCount > 0) playFromIdle()
        else player.togglePlay()
    }

    // Prefers a queue the party guests built.
    function playFromIdle() {
        if (playbackQueue.length) playQueuedTrack(playbackQueue[0])
        else shuffleAll()
    }

    function shuffleAll() {
        const queue = uniqueTracks(availableTracks().filter(track => !library.isOnMissingFolder(track.filePath)))
        if (!queue.length) return
        shufflePlayback(queue)
    }

    Connections {
        target: player
        function onPlaybackRequested(tracks, startIndex) {
            if (!tracks || !tracks.length) return
            const allStream = tracks.every(t => t && t.format === "STREAM")
            if (allStream) {
                const idx = (startIndex >= 0 && startIndex < tracks.length) ? startIndex : 0
                startRadioPlayback(tracks, idx)
                return
            }
            const hasStream = tracks.some(t => t && t.format === "STREAM")
            if (!hasStream) {
                startPlayback(tracks, startIndex, false)
                return
            }
            const targetTrack = (startIndex >= 0 && startIndex < tracks.length) ? tracks[startIndex] : null
            const filtered = tracks.filter(t => t && t.format !== "STREAM")
            if (!filtered.length) return
            let nextIndex = targetTrack ? filtered.indexOf(targetTrack) : 0
            if (nextIndex < 0) nextIndex = 0
            startPlayback(filtered, nextIndex, false)
        }
        // Repeat-one and stop-after-this let the song play to its end.
        function onCrossfadeReady() {
            if (sleepTimerMode !== "track" && repeatMode !== 2) playNext()
        }
        function onTrackEnded() {
            const path = player.currentTrack.filePath
            if (resumePositions[path] !== undefined) {
                const positions = Object.assign({}, resumePositions)
                delete positions[path]
                resumePositions = positions
                appSettings.setValue("player/resumePositions", JSON.stringify(positions))
            }
            if (sleepTimerMode === "track") {
                triggerSleepTimerStop()
            } else if (repeatMode === 2) {
                player.seek(0)
                player.play()
            } else {
                playNext()
            }
        }
        function onTrackUnplayable() {
            const path = String(player.currentTrack.filePath || "")
            if (player.error && path !== addressRetryPath && streaming.hasOtherAddress(path)) {
                addressRetryPath = path
                // The player reports itself stopped straight after this.
                Qt.callLater(waitForServerAddress)
                return
            }
            skipFailedTrack()
        }
        function onPositionChanged() {
            updateActiveLyric()
            playerStateDirty = true
        }
        function onErrorChanged() {
            if (playbackPending) {
                playbackPending = false
                playerStateDirty = true
            }
            if (player.error)
                library.checkMissingFolders()
            if (player.error)
                playlistStatus = qsTr("Couldn't play %1").arg(player.currentTrack.title || "")
            // Only the server's other address may answer on this network.
            const path = player.currentTrack ? String(player.currentTrack.filePath || "") : ""
            if (player.error && isServerPath(path))
                streaming.checkServerAddresses()
        }
        function onCurrentLyricsChanged() {
            lyricsTapSyncing = false
            parsedLyrics = parseLrc(player.currentLyrics)
            updateActiveLyric()
        }
        function onCurrentCoverChecked() {
            if (!songNoticeDue) return
            songNoticeDue = false
            showSongNotice()
        }
        function onCurrentTrackChanged() {
            const currentTrack = player.currentTrack || ({})
            const sameTrack = lastHandledTrack && currentTrack.filePath
                && lastHandledTrack.filePath === currentTrack.filePath
            lastHandledTrack = currentTrack
            tray.setTrack(currentTrack.title || "", currentTrack.artist || "")
            if (sameTrack) {
                if (historyTrackedTrack) historyTrackedTrack = currentTrack
                return
            }
            lyricsTapSyncing = false
            queueRowsShown = queuePageSize
            if (instantMixSeed && !instantMixPaths[currentTrack.filePath])
                instantMixSeed = null
            // Later, once a queue being started is in place.
            Qt.callLater(topUpQueue)
            songNoticeDue = tray.available && !!currentTrack.title && wantsSongNotice()
            noticeAwaitingCover = ""
            resetHistoryTracking(currentTrack)
            const resumeAt = resumePositions[currentTrack.filePath]
            if (resumeAt && !startsAtGivenPosition) {
                player.seek(resumeAt)
                playlistStatus = qsTr("Picking up %n minute(s) in", "", Math.floor(resumeAt / 60000))
            }
            lyricsSyncOffsetMs = appSettings.value(lyricsSyncKey(currentTrack), 0)
            parsedLyrics = parseLrc(player.currentLyrics)
            activeLyricIndex = -1
            activeLyricDisplayIndex = -1
            updateActiveLyric()
            playerStateDirty = true
            persistPlayerState()
            saveServerQueue()
        }
        function onIsPlayingChanged() {
            tray.setPlaying(player.isPlaying)
            if (player.isPlaying) {
                playedSinceLaunch = true
                topUpQueue()
            }
            saveServerQueue()
            if (player.isPlaying) {
                if (phonePlayback.isPlaying) phoneRemote.sendToPhone("pause")
                playbackPending = false
                resumeHistoryTracking()
            } else {
                playbackPending = false
                pauseHistoryTracking()
                persistPlayerState()
            }
        }
        function onPaused() {
            playbackPending = false
        }
        function onVolumeChanged() {
            if (settingsInitialized && !fadeOutTimer.running) appSettings.setValue("player/volume", player.volume)
        }
        function onShuffleEnabledChanged() {
            if (settingsInitialized) appSettings.setValue("player/shuffleEnabled", player.shuffleEnabled)
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: player.isPlaying && !(historyRecordedForTrack && historyScrobbledForTrack)
        onTriggered: {
            if (historyPlayingSince > 0) historyAccumulatedMs += Date.now() - historyPlayingSince
            historyPlayingSince = Date.now()
            recordHistoryIfQualified()
        }
    }

    // Writing settings briefly stalls the UI, so only periodically while playing.
    Timer {
        interval: 15000
        repeat: true
        running: playerStateDirty
        onTriggered: {
            persistPlayerState()
            playerStateDirty = false
        }
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Choose your music folder")
        onAccepted: library.loadFolder(selectedFolder)
    }

    FolderDialog {
        id: autoBackupFolderDialog
        title: qsTr("Choose where to save backups")
        onAccepted: {
            const changed = selectedFolder.toString() !== window.autoBackupFolder
            if (changed) window.autoBackupProblem = ""
            window.autoBackupFolderNew = window.autoBackupFolderNew || changed
            window.autoBackupFolder = selectedFolder.toString()
        }
    }

    FolderDialog {
        id: excludeFolderDialog
        title: qsTr("Select Folder to Exclude")
        onAccepted: {
            const clean = library.localPath(selectedFolder)
            if (clean && !excludedFolders.includes(clean)) {
                window.excludedFolders = excludedFolders.concat([clean])
            }
        }
    }

    // What a backup holds: settings and library state, never passwords, sign-ins or server tokens.
    function backupData() {
        return {
            version: 2,
            timestamp: new Date().toISOString(),
            accentName: window.accentName,
            customAccentColor: window.customAccentColor,
            albumArtRadius: window.albumArtRadius,
            nowPlayingBackdrop: window.nowPlayingBackdrop,
            nowPlayingVisualizer: window.nowPlayingVisualizer,
            downloadRules: window.downloadRules,
            matchPhoneLook: window.matchPhoneLook,
            seekBarStyle: window.seekBarStyle,
            floatingPlayerBar: window.floatingPlayerBar,
            playerBarGlass: window.playerBarGlass,
            playerBarBlur: window.playerBarBlur,
            appTheme: window.appTheme,
            systemDarkTheme: window.systemDarkTheme,
            showRemainingTime: window.showRemainingTime,
            trackDensity: window.trackDensity,
            showFormatBadges: window.showFormatBadges,
            ignoreShortClips: window.ignoreShortClips,
            shortClipSeconds: window.shortClipSeconds,
            defaultLaunchPage: window.defaultLaunchPage,
            sidebarOrder: window.sidebarOrder,
            sidebarHidden: window.sidebarHidden,
            excludedFolders: window.excludedFolders,
            resumeQueueOnLaunch: window.resumeQueueOnLaunch,
            globalShortcutsEnabled: window.globalShortcutsEnabled,
            globalShortcutBindings: window.globalShortcutBindings,
            inAppShortcutBindings: window.inAppShortcutBindings,
            miniPlayerAlwaysOnTop: window.miniPlayerAlwaysOnTop,
            autoplayEnabled: window.autoplayEnabled,
            autoplayEverySource: window.autoplayEverySource,
            crossfadeSeconds: window.crossfadeSeconds,
            sleepFadeOut: window.sleepFadeOut,
            volumeLimitEnabled: window.volumeLimitEnabled,
            maxVolumePercent: window.maxVolumePercent,
            replayGainMode: window.replayGainMode,
            equalizer: player.equalizer,
            equalizerPresets: player.equalizerPresets,
            closeToTray: window.closeToTray,
            startMinimizedToTray: window.startMinimizedToTray,
            nowPlayingNotifications: window.nowPlayingNotifications,
            lyricsFontSize: window.lyricsFontSize,
            appFont: window.appFont,
            lyricsFont: window.lyricsFont,
            libraryLyricsEnabled: window.libraryLyricsEnabled,
            lyricsFontWeight: window.lyricsFontWeight,
            lyricsAlignment: window.lyricsAlignment,
            lyricsActiveStyle: window.lyricsActiveStyle,
            preferLocalLyrics: window.preferLocalLyrics,
            offlineBlackout: window.offlineBlackout,
            svcLrclib: window.svcLrclib,
            svcRadio: window.svcRadio,
            svcDeezer: window.svcDeezer,
            svcItunes: window.svcItunes,
            svcAudiodb: window.svcAudiodb,
            svcWiki: window.svcWiki,
            svcArchive: window.svcArchive,
            svcDiscord: window.svcDiscord,
            favoriteTracks: Backup.keysWithoutSignIn(window.favoriteTracks, (a, b) => a || b),
            playlists: Backup.playlistsWithoutSignIn(window.playlists),
            playCounts: Backup.keysWithoutSignIn(window.playCounts, Math.max),
            seenAt: Backup.keysWithoutSignIn(window.seenAt, Math.min),
            radioFavorites: Backup.withoutSignIn(window.radioFavoriteStations),
            radioCustomStations: Backup.withoutSignIn(window.radioCustomStations),
            homeSections: window.homeSections,
            playerBarButtons: window.playerBarButtons
        }
    }

    FileDialog {
        id: exportBackupDialog
        title: qsTr("Export CassetteCat Backup")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("JSON files (*.json)"), qsTr("All files (*.*)")]
        defaultSuffix: "json"
        onAccepted: {
            const backupData = window.backupData()
            const jsonText = JSON.stringify(backupData, null, 2)
            if (appSettings.exportTextFile(selectedFile, jsonText)) {
                setBackupStatus(qsTr("Backup exported successfully"))
            } else {
                setBackupStatus(qsTr("Export failed"), true)
            }
        }
    }

    FileDialog {
        id: importBackupDialog
        title: qsTr("Import CassetteCat Backup")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("JSON files (*.json)"), qsTr("All files (*.*)")]
        onAccepted: {
            const backup = Backup.read(appSettings.readTextFile(selectedFile))
            if (!backup) return setBackupStatus(qsTr("This file isn't a CassetteCat backup, or it's damaged"), true)
            restoreConfirm.backup = backup
            restoreConfirm.open()
        }
    }

    ConfirmPopup {
        id: restoreConfirm
        property var backup: ({})
        title: qsTr("Restore this backup?")
        message: qsTr("Your settings and radio stations are replaced with the backup's. Likes and play counts are combined with the ones here. Playlists in the backup go back to how they were, and newer ones stay.")
        iconName: "save"
        confirmText: qsTr("Restore")
        onConfirmed: {
            if (window.restoreBackup(backup))
                window.setBackupStatus(qsTr("Backup restored successfully"))
            else
                window.setBackupStatus(qsTr("Play counts or the dates songs were added couldn't be saved. Restart CassetteCat, then restore the backup again."), true)
        }
    }

    FileDialog {
        id: playlistImportDialog
        title: qsTr("Import M3U Playlist")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Playlist files (*.m3u *.m3u8)")]
        onAccepted: importM3u(selectedFile)
    }

    FileDialog {
        id: playlistExportDialog
        title: qsTr("Export M3U Playlist")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Playlist files (*.m3u)")]
        defaultSuffix: "m3u"
        onAccepted: exportM3u(selectedFile)
        onRejected: playlistPendingExport = null
    }

    FileDialog {
        id: exportListeningDialog
        property bool listenBrainz: false
        title: qsTr("Export Listening Record")
        fileMode: FileDialog.SaveFile
        nameFilters: listenBrainz ? [qsTr("ListenBrainz files (*.jsonl)")] : [qsTr("CSV files (*.csv)")]
        defaultSuffix: listenBrainz ? "jsonl" : "csv"
        onAccepted: {
            const exported = library.exportListeningRecord(selectedFile, listenBrainz)
            if (settingsLoader.item) settingsLoader.item.recordExport = {
                listenBrainz: listenBrainz,
                message: exported ? qsTr("Listening record exported.") : qsTr("Export failed: couldn't open the destination file.")
            }
        }

        function openFor(exportListenBrainz) {
            listenBrainz = exportListenBrainz
            selectedFile = StandardPaths.writableLocation(StandardPaths.DocumentsLocation) + "/CassetteCat_Listening_Record_"
                + Qt.formatDate(new Date(), "yyyy-MM-dd") + (listenBrainz ? ".jsonl" : ".csv")
            open()
        }
    }

    Connections {
        target: (typeof smtc !== "undefined") ? smtc : null
        function onPlayRequested() { player.play() }
        function onPauseRequested() {
            console.log("[PLAYER] pause source=SMTC")
            player.pause()
        }
        function onNextRequested() { window.playNext() }
        function onPreviousRequested() { window.playPrevious() }
    }

    Connections {
        target: (typeof mpris !== "undefined") ? mpris : null
        function onPlayRequested() { player.play() }
        function onPauseRequested() { player.pause() }
        function onPlayPauseRequested() { window.playOrPause() }
        function onNextRequested() { window.playNext() }
        function onPreviousRequested() { window.playPrevious() }
        function onRepeatModeChanged(mode) {
            if (window.repeatMode !== mode) window.repeatMode = mode
        }
        function onShuffleRequested(shuffle) {
            if (player.shuffleEnabled === shuffle) return
            const q = window.activePlaybackQueue ? window.activePlaybackQueue() : []
            if (q.length < 2) player.shuffleEnabled = shuffle
            else window.toggleQueueShuffle()
        }
        function onVolumeRequested(volume) {
            window.setPlayerVolume(volume)
        }
        function onQuitRequested() { window.quitApp() }
    }

    Connections {
        target: phoneRemote
        function onPlayRequested() { player.play() }
        function onPauseRequested() { player.pause() }
        function onNextRequested() { window.playNext() }
        function onPreviousRequested() { window.playPrevious() }
        function onShuffleToggleRequested() { window.toggleQueueShuffle() }
        function onRepeatCycleRequested() { window.toggleRepeat() }
        function onVolumeRequested(volume) { window.setPlayerVolume(volume) }
        function onSeekRequested(positionMs) { player.seek(positionMs) }
        function onUpNextNeeded(count) {
            phoneRemote.upNext = remoteUpNext(count)
            phoneRemote.partyWaiting = partySongsWaiting()
        }
        // From the phone's last poll, so the queue may have changed.
        function onQueueTrackRequested(index) {
            const queue = window.activePlaybackQueue()
            if (index >= 0 && index < queue.length) window.playFromQueue(queue[index])
        }
        function onHandoffRequested(tracks, index, positionMs, playing) { window.continueHandoff(tracks, index, positionMs, playing) }
        function onPlaylistReceived(name, trackPaths, sentCount) { window.receivePlaylist(name, trackPaths, sentCount) }
        function onLikesChangeRequested(likePaths, unlikePaths) {
            if (likePaths.length) window.setFavorites(likePaths, true)
            if (unlikePaths.length) window.setFavorites(unlikePaths, false)
        }
        function onPartySongRequested(track, queueIndex, guest) { window.insertPartySong(track, queueIndex, guest) }
        function onQueueSongsRequested(tracks, next) {
            if (next) window.insertTracksNext(tracks)
            else window.appendTracksToQueue(tracks)
        }
        function onQueueMoveRequested(from, to) {
            const queue = window.activePlaybackQueue()
            if (from >= 0 && to >= 0 && from < queue.length && to < queue.length)
                window.reorderQueuedTrack(queue[from], queue[to], from, to)
        }
        function onQueueRemoveRequested(index) {
            const queue = window.activePlaybackQueue()
            if (index >= 0 && index < queue.length) window.removeQueuedTrack(queue[index])
        }
        function onCodeChanged() { window.saveRemoteCodes() }
        function onPairedPhonesChanged() { window.saveRemoteCodes() }
        function onPairingNumberSeenChanged() { appSettings.setValue("services/phoneRemoteNumberSeen", phoneRemote.pairingNumberSeen) }
        function onAllowsUnnumberedChanged() { appSettings.setValue("services/phoneRemoteUnnumbered", phoneRemote.allowsUnnumbered) }
        function onPairingReplaced(name) {
            window.playlistStatus = qsTr("The request from %1 was cancelled, as a phone with a number to compare is asking too").arg(name)
        }
        function onUnnumberedRefused() {
            window.playlistStatus = phoneRemote.pairingNumberSeen
                ? qsTr("An older phone app asked to pair. Update it, or type the code from Settings, Phone Remote into it")
                : qsTr("An older phone app asked to pair. Update it, type the code from Settings, Phone Remote into it, or allow older apps there")
        }
        function onPairingPausedChanged() {
            if (phoneRemote.pairingPaused)
                window.playlistStatus = qsTr("Pairing is paused after several unfinished attempts. You can resume it in Settings, Phone Remote")
        }
    }

    Connections {
        target: globalShortcuts
        function onPlayPauseRequested() { window.playOrPause() }
        function onNextRequested() { window.playNext() }
        function onPreviousRequested() { window.playPrevious() }
        function onFavoriteRequested() {
            if (player.currentTrack && player.currentTrack.filePath) {
                window.toggleFavorite(player.currentTrack.filePath)
            }
        }
        function onSearchRequested() {
            if (window.miniPlayerMode) window.toggleMiniPlayer()
            window.restoreWindow()
            window.openSearchPage()
        }
        function onMiniPlayerRequested() {
            window.toggleMiniPlayer()
        }
        function onAccessHintsRequested(visible) {
            window.accessHintsVisible = visible
        }
        function onAccessKeyRequested(key) {
            const destinations = ({ H: "home", L: "library", I: "stats", J: "jellyfin", U: "subsonic", R: "radio", S: "search", T: "settings" })
            if (destinations[key] === undefined) return
            window.nowPlayingOpen = false
            window.catalogDetailOpen = false
            window.page = destinations[key]
        }
    }

    Connections {
        target: windowFrame
        function onMaximizeClicked() { toggleMaximize() }
    }

    Connections {
        target: tray
        function onShowRequested() {
            window.restoreWindow()
        }
        function onPlayPauseRequested() { window.playOrPause() }
        function onNextRequested() { window.playNext() }
        function onPreviousRequested() { window.playPrevious() }
        function onQuitRequested() { window.quitApp() }
        function onLikeRequested(filePath) { if (!isFavorite(filePath)) toggleFavorite(filePath) }
    }

    Timer {
        id: sleepCountdownTimer
        interval: 1000
        repeat: true
        running: window.sleepTimerMode !== "off" && window.sleepTimerMode !== "track"
        onTriggered: {
            if (window.sleepTimerRemainingSeconds <= 1) {
                stop()
                triggerSleepTimerStop()
            } else {
                window.sleepTimerRemainingSeconds--
                const m = Math.floor(window.sleepTimerRemainingSeconds / 60)
                const s = window.sleepTimerRemainingSeconds % 60
                window.sleepTimerStatus = qsTr("%1m %2s").arg(m).arg(String(s).padStart(2, "0"))
            }
        }
    }

    function startSleepTimer(mode) {
        window.sleepTimerMode = mode
        if (mode === "off") {
            cancelSleepTimer()
            return
        }
        if (mode === "track") {
            window.sleepTimerStatus = qsTr("End of track")
            return
        }
        const mins = parseInt(mode, 10) || 15
        window.sleepTimerRemainingSeconds = mins * 60
        window.sleepTimerStatus = qsTr("%1m").arg(mins)
        sleepCountdownTimer.restart()
    }

    function cancelSleepTimer() {
        window.sleepTimerMode = "off"
        window.sleepTimerStatus = qsTr("Off")
        window.sleepTimerRemainingSeconds = 0
        sleepCountdownTimer.stop()
        if (fadeOutTimer.running) {
            fadeOutTimer.stop()
            player.setVolume(fadeOutTimer.preFadeVolume)
        }
    }

    function triggerSleepTimerStop() {
        if (sleepFadeOut && player.volume > 0.05) {
            fadeOutTimer.preFadeVolume = player.volume
            fadeOutTimer.restart()
        } else {
            console.log("[PLAYER] pause source=sleep-timer")
            player.pause()
            cancelSleepTimer()
        }
    }

    Timer {
        id: fadeOutTimer
        interval: 80
        repeat: true
        property real targetStep: 0.05
        property real preFadeVolume: 1.0
        onTriggered: {
            if (player.volume > targetStep) {
                player.setVolume(Math.max(0.0, player.volume - targetStep))
            } else {
                stop()
                console.log("[PLAYER] pause source=sleep-timer")
                player.pause()
                player.setVolume(preFadeVolume)
                cancelSleepTimer()
            }
        }
    }

    function setPlayerVolume(val) {
        player.setVolume(Math.max(0.0, Math.min(1.0, val)))
    }

    function applyVolumeLimit() {
        player.setVolume(player.volume)
    }

    Component {
        id: miniPlayerComponent

        MiniPlayerWindow {
            playerVisuallyPlaying: window.playerVisuallyPlaying
            albumArtRadius: window.albumArtRadius
            repeatMode: window.repeatMode
            isFavorite: window.isFavorite(player.currentTrack.filePath || "")
            alwaysOnTop: miniPlayerAlwaysOnTop
            displayFont: window.displayFont
            bodyFont: window.bodyFont
            monoFont: window.monoFont
            tracksCount: library.trackCount
            lyricsActiveStyle: window.lyricsActiveStyle
            lyricsAlignment: window.lyricsAlignment
            lyricsFontSize: window.lyricsFontSize
            lyricsFont: window.lyricsFont || window.displayFont
            lyricsFontWeight: window.lyricsFontWeight
            queueEntries: window.queueEntries
            onMoreQueueNeeded: window.showMoreQueue()
            parsedLyrics: window.parsedLyrics
            activeLyricIndex: window.activeLyricIndex
            lyricDisplayItems: window.lyricDisplayItems
            activeLyricDisplayIndex: window.activeLyricDisplayIndex
            showRemainingTime: window.showRemainingTime
            onShowRemainingTimeChanged: {
                if (window.showRemainingTime !== miniPlayerWindow.showRemainingTime) {
                    window.showRemainingTime = miniPlayerWindow.showRemainingTime
                }
            }
            onRestoreRequested: {
                miniPlayerWindow.visible = false
                window.restoreWindow()
            }
            onCloseRequested: {
                miniPlayerWindow.visible = false
                // With the full player closed this was the last window.
                if (!window.visible)
                    window.close()
            }
            onPlayOrPause: window.playOrPause()
            onPlayPrevious: window.playPrevious()
            onPlayNext: window.playNext()
            onToggleRepeat: window.toggleRepeat()
            onToggleFavorite: filePath => window.toggleFavorite(filePath)
            onToggleShuffle: window.toggleQueueShuffle()
            onPlayTrack: track => window.playFromQueue(track)
            onToggleAlwaysOnTop: {
                miniPlayerAlwaysOnTop = !miniPlayerAlwaysOnTop
                player.setWindowAlwaysOnTop(miniPlayerWindow, miniPlayerAlwaysOnTop)
            }
        }
    }

    Loader {
        id: miniPlayerLoader
        active: false
        sourceComponent: miniPlayerComponent
        onLoaded: window.showMiniPlayer()
    }

    Rectangle {
        id: customTitleBar
        enabled: appArea.enabled
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: windowFrame.maximizedMargin
        anchors.leftMargin: windowFrame.maximizedMargin
        anchors.rightMargin: windowFrame.maximizedMargin
        height: 60
        color: titleBarClear ? "transparent" : surfaceSidebar
        z: 200
        Behavior on color { ColorAnimation { duration: UiConstants.durationFast } }

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: borderSubtle
            visible: !titleBarClear
        }

        MouseArea {
            anchors.left: topSidebarHeader.right
            anchors.right: headerActionRow.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            z: 0
            property point pressPos
            onPressed: mouse => {
                pressPos = Qt.point(mouse.x, mouse.y)
            }
            onPositionChanged: mouse => {
                const deltaX = Math.abs(mouse.x - pressPos.x)
                const deltaY = Math.abs(mouse.y - pressPos.y)
                if (deltaX > 4 || deltaY > 4) {
                    window.startSystemMove()
                }
            }
            onDoubleClicked: toggleMaximize()
        }

        Rectangle {
            id: topSidebarHeader
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            width: sidebarPanel.width
            color: surfaceSidebar
            visible: !catalogDetailOpen

            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 1
                color: borderSubtle
            }

            Item {
                anchors.fill: parent

                Image {
                    id: brandLogo
                    anchors.verticalCenter: parent.verticalCenter
                    x: sidebarCollapsed ? Math.round((sidebarPanel.width - width) / 2) : 16
                    width: 28
                    height: 28
                    source: "qrc:/qt/qml/CassetteCat/assets/cassettecat_icon.png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true

                    Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

                    MouseArea {
                        id: brandMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            nowPlayingOpen = false
                            page = "home"
                        }
                    }
                }

                Label {
                    anchors.left: brandLogo.right
                    anchors.leftMargin: 12
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: "CassetteCat"
                    color: textPrimary
                    font.family: displayFont
                    font.pixelSize: 16
                    font.weight: Font.Bold
                    font.letterSpacing: -0.2
                    elide: Text.ElideRight
                    visible: !sidebarCollapsed && opacity > 0.01
                    opacity: Math.max(0.0, Math.min(1.0, (sidebarPanel.width - 90) / (200 - 90)))
                }
            }
        }

        Item {
            anchors.left: topSidebarHeader.right
            anchors.right: headerActionRow.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            visible: !catalogDetailOpen
            z: 10

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 16

                Label {
                    text: shownPage === "home" ? qsTr("Home") : shownPage === "library" ? qsTr("Library") : shownPage === "radio" ? qsTr("Radio") : shownPage === "search" ? qsTr("Search") : shownPage === "stats" ? qsTr("Listening Record") : shownPage === "jellyfin" ? "Jellyfin" : shownPage === "subsonic" ? "Subsonic" : shownPage === "settings" ? qsTr("Settings") : ""
                    color: textPrimary
                    font.family: displayFont
                    font.pixelSize: 22
                    font.weight: Font.Bold
                    font.letterSpacing: -0.3
                    Layout.alignment: Qt.AlignVCenter
                }

                Label {
                    readonly property var pageItem: ({ library: libraryPageLoader, search: searchPageLoader, radio: radioPageLoader,
                                                       jellyfin: jellyfinPageLoader, subsonic: subsonicPageLoader,
                                                       stats: listeningRecordPageLoader })[shownPage]
                    Layout.leftMargin: 12
                    Layout.alignment: Qt.AlignBaseline
                    text: pageItem && pageItem.item ? pageItem.item.countText : ""
                    color: silverDim
                    font.family: bodyFont
                    font.pixelSize: 12
                }

                Item { Layout.fillWidth: true }

                ExpandableSearchBar {
                    id: settingsSearchBar
                    visible: shownPage === "settings"
                    alwaysOpen: true
                    boxSize: 34
                    iconSize: 16
                    expandedWidth: 260
                    placeholder: qsTr("Search settings...")
                    onTextChanged: window.settingsSearchQuery = text
                    onCleared: window.settingsSearchQuery = ""
                    onVisibleChanged: if (!visible) collapse()
                }
            }
        }

        RowLayout {
            anchors.left: parent.left
            anchors.leftMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: headerActionRow.left
            anchors.rightMargin: 16
            spacing: 14
            visible: catalogDetailOpen
            z: 20

            PressDepthIconButton {
                boxSize: 34
                iconSize: 17
                iconName: "chevron-left"
                tint: textPrimary
                tooltipText: qsTr("Back")
                onClicked: closeCatalogDetail()
            }

            Label {
                Layout.fillWidth: true
                text: catalogDetailTitle
                opacity: catalogDetailLoader.item && catalogDetailLoader.item.headingScrolledAway ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: UiConstants.durationFast } }
                color: textPrimary
                font.family: displayFont
                font.pixelSize: 20
                font.weight: Font.Bold
                font.letterSpacing: -0.3
                elide: Text.ElideRight
            }
        }

        Row {
            id: headerActionRow
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            z: 10

            Row {
                visible: windowFrame.linuxButtons.length > 0
                height: 60
                rightPadding: 14
                spacing: 10

                Repeater {
                    model: windowFrame.linuxButtons

                    ButtonBase {
                        id: linuxButton
                        required property string modelData
                        readonly property bool maximized: window.visibility === Window.Maximized
                        anchors.verticalCenter: parent.verticalCenter
                        width: 24
                        height: 24
                        enabled: modelData !== "maximize" || !window.nowPlayingOpen
                        Accessible.name: modelData === "minimize" ? qsTr("Minimize")
                                       : modelData === "close" ? qsTr("Close")
                                       : maximized ? qsTr("Restore") : qsTr("Maximize")
                        onClicked: {
                            if (modelData === "minimize") window.showMinimized()
                            else if (modelData === "close") window.close()
                            else toggleMaximize()
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 12
                            color: linuxButton.isPressed ? Qt.alpha(textPrimary, 0.24)
                                 : linuxButton.isHovered ? (linuxButton.modelData === "close" && !windowFrame.roundButtons ? recordRed : Qt.alpha(textPrimary, 0.16))
                                 : windowFrame.roundButtons ? Qt.alpha(textPrimary, 0.08) : "transparent"
                        }

                        LucideIcon {
                            anchors.centerIn: parent
                            width: 12
                            height: 12
                            icon: linuxButton.modelData === "minimize" ? "minus"
                                : linuxButton.modelData === "close" ? "x"
                                : linuxButton.maximized ? "copy" : "square"
                            color: textPrimary
                        }
                    }
                }
            }

            Row {
                id: winControlRow
                visible: windowFrame.linuxButtons.length === 0
                height: 60

                Rectangle {
                    id: minBtn
                    width: 48
                    height: 60
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Minimize")
                    Accessible.onPressAction: window.showMinimized()
                    color: minBtnMouse.containsMouse ? surfaceElevated : "transparent"

                    Rectangle {
                        anchors.centerIn: parent
                        width: 10
                        height: 1.2
                        color: minBtnMouse.containsMouse ? textPrimary : titleBarIcon
                    }

                    MouseArea {
                        id: minBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.ArrowCursor
                        onClicked: window.showMinimized()
                    }
                }

                Rectangle {
                    id: maxBtn
                    readonly property bool hovered: maxBtnMouse.containsMouse || windowFrame.maximizeHovered
                    width: 48
                    height: 60
                    // Now Playing covers the title bar with its own buttons.
                    enabled: !window.nowPlayingOpen
                    color: hovered ? surfaceElevated : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: window.visibility === Window.Maximized ? qsTr("Restore") : qsTr("Maximize")
                    Accessible.onPressAction: toggleMaximize()
                    Component.onCompleted: windowFrame.setMaximizeButton(maxBtn)

                    Item {
                        anchors.centerIn: parent
                        width: 10
                        height: 10

                        Rectangle {
                            anchors.fill: parent
                            visible: window.visibility !== Window.Maximized
                            color: "transparent"
                            border.width: 1.2
                            border.color: maxBtn.hovered ? textPrimary : titleBarIcon
                            radius: 1
                        }

                        Item {
                            anchors.fill: parent
                            visible: window.visibility === Window.Maximized

                            Rectangle {
                                x: 2
                                y: 0
                                width: 8
                                height: 8
                                color: "transparent"
                                border.width: 1.2
                                border.color: maxBtn.hovered ? textPrimary : titleBarIcon
                                radius: 1
                            }

                            Rectangle {
                                x: 0
                                y: 2
                                width: 8
                                height: 8
                                color: maxBtn.hovered ? surfaceElevated : surfaceSidebar
                                border.width: 1.2
                                border.color: maxBtn.hovered ? textPrimary : titleBarIcon
                                radius: 1
                            }
                        }
                    }

                    MouseArea {
                        id: maxBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.ArrowCursor
                        onClicked: toggleMaximize()
                    }
                }

                Rectangle {
                    id: closeBtn
                    width: 48
                    height: 60
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close")
                    Accessible.onPressAction: window.close()
                    color: closeBtnMouse.containsMouse ? recordRed : "transparent"

                    Label {
                        anchors.centerIn: parent
                        text: "✕"
                        color: closeBtnMouse.containsMouse ? "#FFFFFF" : titleBarIcon
                        font.family: displayFont
                        font.pixelSize: 12
                    }

                    MouseArea {
                        id: closeBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.ArrowCursor
                        onClicked: window.close()
                    }
                }
            }
        }
    }

    Item {
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        anchors.fill: parent
        z: 300

        MouseArea {
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 4
            cursorShape: Qt.SizeVerCursor
            onPressed: window.startSystemResize(Qt.TopEdge)
        }
        MouseArea {
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 4
            cursorShape: Qt.SizeVerCursor
            onPressed: window.startSystemResize(Qt.BottomEdge)
        }
        MouseArea {
            anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 4
            cursorShape: Qt.SizeHorCursor
            onPressed: window.startSystemResize(Qt.LeftEdge)
        }
        MouseArea {
            anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 4
            cursorShape: Qt.SizeHorCursor
            onPressed: window.startSystemResize(Qt.RightEdge)
        }
        MouseArea {
            anchors.left: parent.left; anchors.top: parent.top; width: 8; height: 8
            cursorShape: Qt.SizeFDiagCursor
            onPressed: window.startSystemResize(Qt.TopEdge | Qt.LeftEdge)
        }
        MouseArea {
            anchors.right: parent.right; anchors.top: parent.top; width: 8; height: 8
            cursorShape: Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(Qt.TopEdge | Qt.RightEdge)
        }
        MouseArea {
            anchors.left: parent.left; anchors.bottom: parent.bottom; width: 8; height: 8
            cursorShape: Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(Qt.BottomEdge | Qt.LeftEdge)
        }
        MouseArea {
            anchors.right: parent.right; anchors.bottom: parent.bottom; width: 8; height: 8
            cursorShape: Qt.SizeFDiagCursor
            onPressed: window.startSystemResize(Qt.BottomEdge | Qt.RightEdge)
        }
    }

    // Drags within the app carry a source and go to their own drop areas.
    DropArea {
        anchors.fill: parent
        onEntered: drag => drag.accepted = drag.hasUrls && !drag.source
        onDropped: drop => {
            const tracks = library.openPaths(drop.urls.map(url => library.localPath(url)))
            if (tracks.length) player.requestPlayback(tracks, 0)
            drop.accept(Qt.CopyAction)
        }
    }

    Item {
        id: appArea
        // Keeps Tab within Now Playing once it covers the page.
        enabled: !(nowPlayingOpen && nowPlayingLoader.item && nowPlayingLoader.item.opacity === 1)
        anchors.top: customTitleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: windowFrame.maximizedMargin
        anchors.rightMargin: windowFrame.maximizedMargin
        anchors.bottomMargin: windowFrame.maximizedMargin

        Item {
            id: mainBodyArea
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: floatingPlayerBar ? parent.bottom : miniPlayerDock.top

            Rectangle {
                id: sidebarPanel
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                width: sidebarCollapsed ? 64 : 200
                color: surfaceSidebar
                clip: true

                Behavior on width {
                    NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    width: 1
                    color: borderSubtle
                }

                Column {
                    id: navTopColumn
                    anchors.top: parent.top
                    anchors.topMargin: 10
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 4

                    Repeater {
                        model: window.visibleSidebarPages

                        NavItem {
                            required property string modelData
                            appWindow: window
                            sidebarWidth: sidebarPanel.width
                            sidebarCollapsed: window.sidebarCollapsed
                            destination: modelData
                            iconName: window.sidebarPageIcon(modelData)
                            label: window.sidebarPageLabel(modelData)
                            preserveIconColor: modelData === "jellyfin" || modelData === "subsonic"
                            accessHintsVisible: window.accessHintsVisible
                            accessKey: ({ home: "H", library: "L", jellyfin: "J", subsonic: "U", radio: "R", search: "S", stats: "I" })[modelData]
                        }
                    }
                }

                Column {
                    id: navBottomColumn
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 4

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: sidebarCollapsed ? 28 : 170
                        height: 1
                        color: borderSubtle
                        opacity: 0.6
                        Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }

                    Item { width: 1; height: 2 }

                    NavItem { appWindow: window; sidebarWidth: sidebarPanel.width; sidebarCollapsed: window.sidebarCollapsed; destination: "settings"; iconName: "settings"; label: qsTr("Settings"); accessHintsVisible: window.accessHintsVisible; accessKey: "T" }

                    Item {
                        id: bottomToggleItem
                        width: sidebarPanel.width
                        height: 40

                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            width: sidebarCollapsed ? 44 : 180
                            height: 40
                            radius: 8
                            color: toggleMouse.containsMouse ? surfaceCardHover : "transparent"

                            Behavior on color { ColorAnimation { duration: 120 } }

                            LucideIcon {
                                anchors.left: parent.left
                                anchors.leftMargin: sidebarCollapsed ? 12 : 14
                                anchors.verticalCenter: parent.verticalCenter
                                width: 20
                                height: 20
                                icon: "panel-left"
                                color: toggleMouse.containsMouse ? textPrimary : silverDim

                                Behavior on anchors.leftMargin { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                                Behavior on color { ColorAnimation { duration: 120 } }
                            }

                            Label {
                                anchors.left: parent.left
                                anchors.leftMargin: 46
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Collapse")
                                color: toggleMouse.containsMouse ? textPrimary : textSecondary
                                font.family: displayFont
                                font.pixelSize: 13
                                visible: !sidebarCollapsed && opacity > 0.01
                                opacity: Math.max(0.0, Math.min(1.0, (sidebarPanel.width - 90) / (200 - 90)))

                                Behavior on color { ColorAnimation { duration: 120 } }
                            }
                        }

                        MouseArea {
                            id: toggleMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                sidebarCollapsed = !sidebarCollapsed
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: contentPanel
                anchors.top: parent.top
                anchors.left: sidebarPanel.right
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                color: surfaceBase
                clip: true

                StackLayout {
                    id: mainStack
                    anchors.fill: parent
                    currentIndex: ["home", "library", "search", "radio", "jellyfin", "subsonic", "stats", "settings"].indexOf(shownPage)

                    transform: Translate { id: pageTranslate }
                    onCurrentIndexChanged: pageEnter.restart()

                    EnterAnimation {
                        id: pageEnter
                        target: mainStack
                        shift: pageTranslate
                    }

                    Loader {
                        id: homePageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        // Waits for the saved page, or Home is built and discarded.
                        active: settingsInitialized && (page === "home" || shownPage === "home") && !pagesAway

                        sourceComponent: Component {
                            HomePage {
                                appWindow: window
                                libraryModel: library
                                spotlightTrack: window.spotlightTrack
                                quickPicks: window.quickPicks
                                heavyRotation: window.heavyRotation
                                recentlyPlayed: window.recentlyPlayed
                                recentlyAdded: window.recentlyAdded
                                forgottenFavs: window.forgottenFavs
                                onThisDay: window.onThisDay
                                onThisDayDate: window.onThisDayDate
                                albumsRotation: window.albumsRotation
                                artistsRotation: window.artistsRotation
                                greeting: window.greeting
                                greetingSubtitle: window.greetingSubtitle
                                albumCount: window.albumCount
                                artistCount: window.artistCount
                                initialScrollPosition: window.homeScrollPosition
                                onScrollPositionChanged: position => window.homeScrollPosition = position
                            }
                        }
                    }

                    Loader {
                        id: libraryPageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "library" || shownPage === "library") && !pagesAway

                        sourceComponent: Component {
                            LibraryPage {
                                appWindow: window
                                libraryModel: library
                            }
                        }
                    }

                    Loader {
                        id: searchPageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "search" || shownPage === "search") && !pagesAway
                        property bool focusOnShow: false
                        onLoaded: if (focusOnShow && window.shownPage === "search") {
                            focusOnShow = false
                            window.focusSearchInput()
                        }

                        sourceComponent: Component {
                            SearchPage {
                                appWindow: window
                                libraryModel: library
                                playerController: player
                            }
                        }
                    }

                    Loader {
                        id: radioPageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "radio" || shownPage === "radio") && !pagesAway

                        sourceComponent: Component {
                            RadioPage {
                                appWindow: window
                                playerController: player
                            }
                        }
                    }

                    Loader {
                        id: jellyfinPageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "jellyfin" || shownPage === "jellyfin") && !pagesAway

                        sourceComponent: Component {
                            JellyfinPage {
                                appWindow: window
                                streamingController: streaming
                            }
                        }
                    }

                    Loader {
                        id: subsonicPageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "subsonic" || shownPage === "subsonic") && !pagesAway

                        sourceComponent: Component {
                            SubsonicPage {
                                appWindow: window
                                streamingController: streaming
                            }
                        }
                    }

                    Loader {
                        id: listeningRecordPageLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "stats" || shownPage === "stats") && !pagesAway

                        sourceComponent: Component {
                            ListeningRecordPage {
                                appWindow: window
                                tracks: {
                                    libraryRevision
                                    return window.availableTracks()
                                }
                            }
                        }
                    }

                    Loader {
                        id: settingsLoader
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        asynchronous: true
                        active: (page === "settings" || shownPage === "settings") && !pagesAway
                        sourceComponent: Component {
                            SettingsPage {
                                id: settingsRoot
                                anchors.fill: parent
                                appWindow: window
                                tagScan: libraryTagScan
                                currentSection: window.settingsSection
                                trackCount: library.trackCount
                                libraryFolders: library.folders
                                closeToTray: window.closeToTray
                                startMinimizedToTray: window.startMinimizedToTray
                                nowPlayingNotifications: window.nowPlayingNotifications
                                trayAvailable: tray.available
                                audioOutputs: player.audioOutputs
                                audioDeviceId: player.audioDeviceId
                                resumeQueueOnLaunch: window.resumeQueueOnLaunch
                                globalShortcutsEnabled: window.globalShortcutsEnabled
                                globalShortcutsSupported: window.globalShortcutsSupported
                                globalShortcutStatus: window.globalShortcutStatus
                                globalShortcutBindings: window.globalShortcutBindings
                                inAppShortcutBindings: window.inAppShortcutBindings
                                inAppShortcutActions: shortcutDefinitions.inAppActions
                                inAppShortcutStatus: window.inAppShortcutStatus
                                inAppShortcutRefused: window.inAppShortcutRefused
                                miniPlayerAlwaysOnTop: window.miniPlayerAlwaysOnTop
                                lyricsFontSize: window.lyricsFontSize
                                defaultLaunchPage: window.defaultLaunchPage
                                excludedFolders: window.excludedFolders
                                ignoreShortClips: window.ignoreShortClips
                                shortClipSeconds: window.shortClipSeconds
                                songSortMetric: window.songSortMetric
                                trackDensity: window.trackDensity
                                showFormatBadges: window.showFormatBadges
                                accentName: window.accentName
                                customAccentColor: window.customAccentColor
                                albumArtRadius: window.albumArtRadius
                                nowPlayingBackdrop: window.nowPlayingBackdrop
                                seekBarStyle: window.seekBarStyle
                                floatingPlayerBar: window.floatingPlayerBar
                                nowPlayingVisualizer: window.nowPlayingVisualizer
                                playerBarGlass: window.playerBarGlass
                                playerBarBlur: window.playerBarBlur
                                appTheme: window.appTheme
                                showRemainingTime: window.showRemainingTime
                                sleepTimerMode: window.sleepTimerMode
                                sleepTimerStatus: window.sleepTimerStatus
                                sleepFadeOut: window.sleepFadeOut
                                downloadRules: window.downloadRules
                                autoplayEnabled: window.autoplayEnabled
                                autoplayEverySource: window.autoplayEverySource
                                crossfadeSeconds: window.crossfadeSeconds
                                volumeLimitEnabled: window.volumeLimitEnabled
                                maxVolumePercent: window.maxVolumePercent
                                replayGainMode: window.replayGainMode
                                preferLocalLyrics: window.preferLocalLyrics
                                lyricsAlignment: window.lyricsAlignment
                                lyricsActiveStyle: window.lyricsActiveStyle
                                offlineBlackout: window.offlineBlackout
                                svcLrclib: window.svcLrclib
                                svcRadio: window.svcRadio
                                svcDeezer: window.svcDeezer
                                svcItunes: window.svcItunes
                                svcAudiodb: window.svcAudiodb
                                svcWiki: window.svcWiki
                                svcArchive: window.svcArchive
                                svcDiscord: window.svcDiscord
                                svcPhoneRemote: window.svcPhoneRemote
                                matchPhoneLook: window.matchPhoneLook
                                onMatchPhoneLookSelected: value => window.matchPhoneLook = value
                                scrobbleListenBrainzEnabled: window.scrobbleListenBrainzEnabled
                                scrobbleListenBrainzUser: window.scrobbleListenBrainzUser
                                scrobbleListenBrainzConnected: window.scrobbleListenBrainzConnected
                                scrobbleLibreFmEnabled: window.scrobbleLibreFmEnabled
                                scrobbleLibreFmUser: window.scrobbleLibreFmUser
                                scrobbleLibreFmConnected: window.scrobbleLibreFmConnected
                                scrobbleLastFmEnabled: window.scrobbleLastFmEnabled
                                scrobbleLastFmUser: window.scrobbleLastFmUser
                                scrobbleLastFmConnected: window.scrobbleLastFmConnected
                                updateStatusText: window.updateStatusText
                                updateChecking: window.updateChecking
                                updateAvailable: window.updateAvailableState
                                updateReady: window.updateReady
                                updateUrl: window.updateUrl

                                onAddLibraryFolderRequested: folderDialog.open()
                                onRemoveLibraryFolderRequested: path => library.removeFolder(path)
                                onResumeQueueOnLaunchSelected: value => window.resumeQueueOnLaunch = value
                                onGlobalShortcutsEnabledSelected: value => window.chooseGlobalShortcuts(value)
                                onGlobalShortcutSelected: (action, shortcut) => {
                                    if (globalShortcuts.setShortcut(action, shortcut)) {
                                        appSettings.setValue("ui/globalShortcut/" + action, globalShortcuts.shortcuts[action])
                                    }
                                }
                                onInAppShortcutSelected: (action, shortcut) => window.setInAppShortcut(action, shortcut)
                                onMiniPlayerAlwaysOnTopSelected: value => window.miniPlayerAlwaysOnTop = value
                                onAudioDeviceSelected: value => {
                                    player.setAudioDevice(value)
                                    appSettings.setValue("player/audioDeviceId", value)
                                }
                                onLyricsFontSizeSelected: value => window.lyricsFontSize = value
                                onDefaultLaunchPageSelected: value => window.defaultLaunchPage = value
                                onAddExcludeRequested: excludeFolderDialog.open()
                                onRemoveExcludeRequested: path => window.excludedFolders = window.excludedFolders.filter(p => p !== path)
                                onIgnoreShortClipsSelected: value => window.ignoreShortClips = value
                                onShortClipSecondsSelected: value => window.shortClipSeconds = value
                                onSongSortSelected: value => window.songSortMetric = value
                                onTrackDensitySelected: value => window.trackDensity = value
                                onShowFormatBadgesSelected: value => window.showFormatBadges = value
                                onAccentSelected: value => window.accentName = value
                                onCustomAccentSelected: hex => {
                                    window.customAccentColor = hex
                                    window.accentName = "custom"
                                }
                                onAlbumArtRadiusSelected: value => window.albumArtRadius = value
                                onNowPlayingBackdropSelected: value => window.nowPlayingBackdrop = value
                                onSeekBarStyleSelected: value => window.seekBarStyle = value
                                onFloatingPlayerBarSelected: value => window.floatingPlayerBar = value
                                onNowPlayingVisualizerSelected: value => window.nowPlayingVisualizer = value
                                onPlayerBarGlassSelected: value => window.playerBarGlass = value
                                onPlayerBarBlurSelected: value => window.playerBarBlur = value
                                onAppThemeSelected: value => window.appTheme = value
                                onShowRemainingTimeSelected: value => window.showRemainingTime = value
                                onSleepTimerSelected: mode => window.startSleepTimer(mode)
                                onSleepTimerCancelled: window.cancelSleepTimer()
                                onSleepFadeOutSelected: value => window.sleepFadeOut = value
                                onDownloadRulesSelected: value => window.downloadRules = window.validDownloadRules(value)
                                onDownloadsRemoveRequested: window.removeDownloads()
                                onAutoplaySelected: value => window.autoplayEnabled = value
                                onAutoplayEverySourceSelected: value => window.autoplayEverySource = value
                                onCrossfadeSelected: value => window.crossfadeSeconds = value
                                onVolumeLimitSelected: value => window.volumeLimitEnabled = value
                                onMaxVolumeSelected: value => window.maxVolumePercent = value
                                onReplayGainModeSelected: value => window.replayGainMode = value
                                onPreferLocalLyricsSelected: value => window.preferLocalLyrics = value
                                onLyricsAlignmentSelected: value => window.lyricsAlignment = value
                                onLyricsActiveStyleSelected: value => window.lyricsActiveStyle = value
                                onOfflineBlackoutSelected: value => {
                                    window.offlineBlackout = value
                                }
                                onServiceToggleRequested: (name, value) => {
                                    if (name === "lrclib") window.svcLrclib = value
                                    else if (name === "radio") window.svcRadio = value
                                    else if (name === "deezer") window.svcDeezer = value
                                    else if (name === "itunes") window.svcItunes = value
                                    else if (name === "audiodb") window.svcAudiodb = value
                                    else if (name === "wiki") window.svcWiki = value
                                    else if (name === "archive") window.svcArchive = value
                                    else if (name === "discord") window.svcDiscord = value
                                    else if (name === "phoneRemote") window.svcPhoneRemote = value
                                }
                                onOpenJellyfinRequested: page = "jellyfin"
                                onOpenSubsonicRequested: page = "subsonic"
                                onExportBackupRequested: exportBackupDialog.open()
                                onExportListeningRecordRequested: listenBrainz => exportListeningDialog.openFor(listenBrainz)
                                onImportBackupRequested: importBackupDialog.open()
                                onCloseToTraySelected: value => window.closeToTray = value
                                onStartMinimizedToTraySelected: value => window.startMinimizedToTray = value
                                onNowPlayingNotificationsSelected: value => window.nowPlayingNotifications = value
                                onScrobbleListenBrainzToggled: value => window.scrobbleListenBrainzEnabled = value
                                onDisconnectListenBrainzRequested: {
                                    services.disconnectListenBrainz()
                                    window.scrobbleListenBrainzConnected = false
                                    window.scrobbleListenBrainzUser = ""
                                    window.scrobbleListenBrainzEnabled = false
                                }
                                onScrobbleLibreFmToggled: value => window.scrobbleLibreFmEnabled = value
                                onDisconnectLibreFmRequested: {
                                    services.disconnectScrobbleAccount("librefm")
                                    window.scrobbleLibreFmConnected = false
                                    window.scrobbleLibreFmUser = ""
                                    window.scrobbleLibreFmEnabled = false
                                }
                                onScrobbleLastFmToggled: value => window.scrobbleLastFmEnabled = value
                                onDisconnectLastFmRequested: {
                                    services.disconnectScrobbleAccount("lastfm")
                                    window.scrobbleLastFmConnected = false
                                    window.scrobbleLastFmUser = ""
                                    window.scrobbleLastFmEnabled = false
                                }
                                onCheckUpdatesRequested: window.checkForUpdates()
                                onWhatsNewRequested: whatsNewSheet.open()
                                onDownloadUpdateRequested: window.downloadUpdate()
                                onSectionSelected: section => {
                                    window.settingsSection = section
                                    appSettings.setValue("ui/settingsSection", section)
                                }
                                // Under Now Playing, choosing a section only changes the setting.
                                Connections {
                                    target: window
                                    function onSettingsSectionChanged() { settingsRoot.chooseSection(window.settingsSection) }
                                }
                            }
                        }
                    }
                }

                LoadingBar {
                    anchors.fill: parent
                    visible: window.page !== window.shownPage || window.coversLoading > 0
                        || (window.pageLoader !== null && window.pageLoader.status === Loader.Loading)
                }
            }
        }

        Loader {
            id: catalogDetailLoader
            anchors.top: parent.top
            anchors.topMargin: -catalogTopInset
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: floatingPlayerBar ? parent.bottom : miniPlayerDock.top
            z: 350
            // Held until the exit animation ends, or the page unloads briefly before it and flashes on reload.
            property bool kept: false
            active: (catalogDetailOpen || kept) && !pagesAway
            transform: Translate { id: detailShift }
            onLoaded: {
                kept = true
                detailEnter.restart()
            }
            onActiveChanged: if (!active) kept = false

            EnterAnimation {
                id: detailEnter
                target: catalogDetailLoader
                shift: detailShift
                axis: "x"
                distance: 32
            }

            ParallelAnimation {
                id: detailExit
                onFinished: catalogDetailLoader.kept = false
                NumberAnimation { target: catalogDetailLoader; property: "opacity"; to: 0; duration: UiConstants.durationFast; easing.type: Easing.InCubic }
                NumberAnimation { target: detailShift; property: "x"; to: 24; duration: UiConstants.durationFast; easing.type: Easing.InCubic }
            }

            Connections {
                target: window
                function onCatalogDetailOpenChanged() {
                    if (catalogDetailOpen) {
                        detailExit.stop()
                        if (catalogDetailLoader.item) detailEnter.restart()
                    } else {
                        detailExit.restart()
                    }
                }
                function onCatalogDetailTitleChanged() {
                    if (catalogDetailOpen && catalogDetailLoader.item) detailEnter.restart()
                }
            }

            sourceComponent: Component {
                CatalogDetail {
                    anchors.fill: parent
                    appWindow: window
                    mode: catalogDetailMode
                    title: catalogDetailTitle
                    tracks: catalogDetailTracks
                    heroTrack: catalogDetailHeroTrack
                    onBackRequested: closeCatalogDetail()
                    onAlbumRequested: function(name, track) {
                        openCatalogDetail("album", name, track)
                    }
                }
            }
        }

        RectangularShadow {
            anchors.fill: miniPlayerDock
            visible: floatingPlayerBar
            z: miniPlayerDock.z
            radius: miniPlayerDock.radius
            offset.y: 6
            blur: 24
            color: Qt.rgba(0, 0, 0, 0.45)
        }

        Rectangle {
            id: miniPlayerDock
            readonly property real floatMargin: 12
            readonly property real sideGap: Math.max(floatMargin, (parent.width - sidebarPanel.width - 1040) / 2)
            z: 400
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: floatingPlayerBar ? sidebarPanel.width + sideGap : 0
            anchors.rightMargin: floatingPlayerBar ? sideGap : 0
            anchors.bottomMargin: floatingPlayerBar ? floatMargin : 0
            height: floatingPlayerBar ? 80 : 88
            radius: floatingPlayerBar ? height / 2 : 0
            color: glass ? Qt.alpha(surfaceDock, glassLevel.tint) : surfaceDock
            border.width: floatingPlayerBar && !glass ? 1 : 0
            border.color: borderVariant
            readonly property bool glass: floatingPlayerBar && playerBarGlass
            readonly property var glassLevel: ({ clear: { blur: 0, tint: 0.1 }, light: { blur: 16, tint: 0.25 },
                                                 medium: { blur: 40, tint: 0.4 }, strong: { blur: 64, tint: 0.6 } })[playerBarBlur]

            // Otherwise the page takes the mouse between the bar's buttons.
            HoverHandler {
                blocking: true
                cursorShape: Qt.ArrowCursor
            }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onWheel: wheel => wheel.accepted = true
            }

            // Both page layers start at this corner, so the bar's place is the page's.
            ShaderEffectSource {
                id: dockBackdrop
                anchors.fill: parent
                visible: false
                sourceItem: !miniPlayerDock.glass ? null : catalogDetailLoader.item ? catalogDetailLoader : mainBodyArea
                // In the captured page's coordinates; detail pages sit higher.
                sourceRect: Qt.rect(miniPlayerDock.x - (sourceItem ? sourceItem.x : 0), miniPlayerDock.y - (sourceItem ? sourceItem.y : 0),
                                    miniPlayerDock.width, miniPlayerDock.height)
            }

            Item {
                id: dockMask
                anchors.fill: parent
                visible: false
                layer.enabled: true
                Rectangle {
                    anchors.fill: parent
                    radius: miniPlayerDock.radius
                }
            }

            MultiEffect {
                anchors.fill: parent
                // Below the bar's fill, which tints the blur.
                z: -1
                visible: miniPlayerDock.glass
                source: dockBackdrop
                blurEnabled: miniPlayerDock.glassLevel.blur > 0
                blur: 1
                blurMax: miniPlayerDock.glassLevel.blur
                saturation: miniPlayerDock.glassLevel.blur > 0 ? 0.4 : 0
                // Time and volume have no backing, so a bright page is toned down.
                brightness: lightTheme ? 0.3 : -0.3
                autoPaddingEnabled: false
                maskEnabled: true
                maskSource: dockMask
            }

            // Refraction: the rim samples from further out, so it moves against the middle while scrolling.
            ShaderEffectSource {
                id: dockRimSource
                anchors.fill: parent
                visible: false
                sourceItem: dockBackdrop.sourceItem
                sourceRect: Qt.rect(dockBackdrop.sourceRect.x - 4, dockBackdrop.sourceRect.y - 4, miniPlayerDock.width + 8, miniPlayerDock.height + 8)
            }

            Item {
                id: dockRimMask
                anchors.fill: parent
                visible: false
                layer.enabled: true
                layer.effect: MultiEffect {
                    blurEnabled: true
                    blur: 1
                    blurMax: 16
                    autoPaddingEnabled: false
                }
                Rectangle {
                    anchors.fill: parent
                    radius: miniPlayerDock.radius
                    color: "transparent"
                    border.width: 10
                    border.color: "white"
                }
            }

            // The softened edge spills past the ends.
            Item {
                anchors.fill: parent
                z: -1
                visible: miniPlayerDock.glass
                layer.enabled: visible
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: dockMask
                    autoPaddingEnabled: false
                }

                MultiEffect {
                    anchors.fill: parent
                    source: dockRimSource
                    blurEnabled: miniPlayerDock.glassLevel.blur > 0
                    blur: 1
                    blurMax: miniPlayerDock.glassLevel.blur / 2
                    saturation: miniPlayerDock.glassLevel.blur > 0 ? 0.4 : 0
                    brightness: lightTheme ? 0.3 : -0.3
                    autoPaddingEnabled: false
                    maskEnabled: true
                    maskSource: dockRimMask
                    maskSpreadAtMin: 1
                }
            }

            Rectangle {
                anchors.fill: parent
                visible: miniPlayerDock.glass
                radius: miniPlayerDock.radius
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.12) }
                    GradientStop { position: 0.4; color: "transparent" }
                    GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.24) }
                }
            }

            DropArea {
                id: queueDropArea
                anchors.fill: parent
                z: 2
                onEntered: drag => drag.accepted = !!(drag.source && drag.source.track
                    && drag.source.track.format !== "STREAM")
                onDropped: drop => {
                    if (window.appendToQueue(drop.source.track)) drop.accepted = true
                }

                Rectangle {
                    anchors.fill: parent
                    visible: queueDropArea.containsDrag
                    radius: miniPlayerDock.radius
                    color: "transparent"
                    border.width: 1
                    border.color: recordRed

                    Label {
                        anchors.centerIn: parent
                        text: qsTr("Add to queue")
                        color: accentText
                        font.family: monoFont
                        font.pixelSize: 11
                        font.weight: Font.Bold
                    }
                }
            }

            Rectangle {
                visible: !floatingPlayerBar
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: borderSubtle
            }

            TrackContextMenu {
                id: dockTrackMenu
                appWindow: window
                // Taken on open, so a song ending meanwhile isn't acted on.
                onAboutToShow: track = player.currentTrack
            }

            RowLayout {
                id: dockRow
                // The volume slider gives way first; 158 is the divider and slider, matched on both sides to centre the transport.
                readonly property real sideWidth: Math.max(340, dockToolsFace.implicitWidth + (compact ? 0 : 158))
                readonly property bool compact: width < 2 * Math.max(340, dockToolsFace.implicitWidth + 158) + 180
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: 20
                spacing: compact ? 12 : 20

                RowLayout {
                    Layout.preferredWidth: dockRow.sideWidth
                    Layout.maximumWidth: dockRow.sideWidth
                    spacing: 12

                    Rectangle {
                        Layout.preferredWidth: floatingPlayerBar ? 48 : 52
                        Layout.preferredHeight: Layout.preferredWidth
                        radius: window.albumArtRadius === 0 ? 0 : (window.albumArtRadius <= 8 ? 6 : 10)
                        clip: true
                        color: surfaceCard
                        border.width: 1
                        border.color: borderVariant

                        Cover {
                            anchors.fill: parent
                            track: shownPlayer.currentTrack
                            radius: parent.radius
                            keepPreviousArtwork: true
                            cacheArtwork: !phoneInDock
                            visible: !!shownPlayer.currentTrack.filePath || !!shownPlayer.currentTrack.artworkUrl
                        }

                        Image {
                            anchors.centerIn: parent
                            width: 34
                            height: 34
                            source: "qrc:/qt/qml/CassetteCat/assets/06-calico-player.png"
                            fillMode: Image.PreserveAspectFit
                            visible: !shownPlayer.currentTrack.filePath && !shownPlayer.currentTrack.artworkUrl
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mouse => dockClicked(mouse.button)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 90
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: phoneInDock ? phonePlayback.title : (player.currentTrack.title || (library.trackCount > 0 ? qsTr("CassetteCat Audio") : qsTr("Library Empty")))
                            color: textPrimary
                            font.family: displayFont
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                onClicked: mouse => dockClicked(mouse.button)
                            }
                        }

                        Label {
                            id: dockArtistLabel
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            leftPadding: phoneInDock ? 18 : 0
                            text: phoneInDock
                                  ? phonePlayback.artist || phonePlayback.name
                                  : player.currentTrack.artist || (library.trackCount > 0 ? qsTr("Pick a track to start playback") : qsTr("Choose a music folder to begin"))
                            color: !phoneInDock && dockArtistMouse.containsMouse && player.currentTrack.artist ? textPrimary : textSecondary

                            LucideIcon {
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                width: 13
                                height: 13
                                visible: phoneInDock
                                icon: "smartphone"
                                color: recordRed
                            }
                            font.family: bodyFont
                            font.pixelSize: 12
                            font.underline: dockArtistMouse.containsMouse && !!player.currentTrack.artist && !phoneInDock
                            elide: Text.ElideRight

                            MouseArea {
                                id: dockArtistMouse
                                anchors.fill: parent
                                enabled: !phoneInDock
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: player.currentTrack.artist ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: mouse => {
                                    if (mouse.button === Qt.RightButton) {
                                        if (player.currentTrack.filePath) {
                                            dockTrackMenu.popup()
                                        }
                                    } else if (player.currentTrack.artist) {
                                        openCatalogDetail("artist", player.currentTrack.artist, player.currentTrack)
                                    }
                                }
                            }
                        }
                    }

                    PressDepthIconButton {
                        readonly property string likePath: shownPlayer.currentTrack.filePath || ""
                        Layout.alignment: Qt.AlignVCenter
                        boxSize: 32
                        iconSize: 16
                        iconName: "heart"
                        visible: !!likePath
                        tint: isFavorite(likePath) ? recordRed : silverDim
                        tooltipText: isFavorite(likePath) ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
                        onClicked: toggleFavorite(likePath)
                    }

                    PressDepthIconButton {
                        id: dockTrackMenuButton
                        Layout.alignment: Qt.AlignVCenter
                        boxSize: 32
                        iconSize: 16
                        iconName: "more-vertical"
                        visible: !phoneInDock && !!player.currentTrack.filePath
                        tint: silverDim
                        tooltipText: qsTr("Track options")
                        onClicked: {
                            if (dockTrackMenu.visible) {
                                dockTrackMenu.close()
                                return
                            }
                            dockTrackMenu.parent = dockTrackMenuButton
                            dockTrackMenu.x = 0
                            // Above the whole bar, not only the button. Bound: the menu settles its height after opening.
                            const barTop = miniPlayerDock.mapToItem(dockTrackMenuButton, 0, 0).y
                            dockTrackMenu.y = Qt.binding(() => barTop - dockTrackMenu.height - 8)
                            dockTrackMenu.open()
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: floatingPlayerBar ? 4 : 0
                    spacing: floatingPlayerBar ? 0 : 2

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: floatingPlayerBar ? 12 : 14

                        TransportButton {
                            Layout.alignment: Qt.AlignVCenter
                            buttonSize: floatingPlayerBar ? 30 : 34
                            visible: phoneInDock
                            iconName: "laptop"
                            iconColor: textPrimary
                            tooltipText: qsTr("Play Here")
                            onClicked: phoneRemote.sendToPhone("handoff")
                        }

                        TransportButton {
                            Layout.alignment: Qt.AlignVCenter
                            buttonSize: floatingPlayerBar ? 30 : 34
                            iconName: "shuffle"
                            visible: !phoneInDock
                            accented: player.shuffleEnabled
                            tooltipText: player.shuffleEnabled ? qsTr("Shuffle On") : qsTr("Shuffle Off")
                            onClicked: toggleQueueShuffle()
                        }

                        TransportButton {
                            Layout.alignment: Qt.AlignVCenter
                            buttonSize: floatingPlayerBar ? 34 : 38
                            iconName: "skip-back"
                            iconColor: textPrimary
                            tooltipText: phoneInDock ? qsTr("Previous on %1").arg(phonePlayback.name) : qsTr("Previous")
                            onClicked: shownPrevious()
                        }

                        TransportButton {
                            Layout.alignment: Qt.AlignVCenter
                            buttonSize: floatingPlayerBar ? 42 : 46
                            iconName: shownPlaying ? "pause" : "play"
                            accented: true
                            iconColor: recordRed
                            tooltipText: !phoneInDock ? (shownPlaying ? qsTr("Pause") : qsTr("Play"))
                                : (shownPlaying ? qsTr("Pause on %1") : qsTr("Play on %1")).arg(phonePlayback.name)
                            onClicked: {
                                if (phoneInDock) {
                                    phonePlayer.togglePlay()
                                } else {
                                    playOrPause()
                                }
                            }
                        }

                        TransportButton {
                            Layout.alignment: Qt.AlignVCenter
                            buttonSize: floatingPlayerBar ? 34 : 38
                            iconName: "skip-forward"
                            iconColor: textPrimary
                            tooltipText: phoneInDock ? qsTr("Next on %1").arg(phonePlayback.name) : qsTr("Next")
                            onClicked: shownNext()
                        }

                        TransportButton {
                            Layout.alignment: Qt.AlignVCenter
                            buttonSize: floatingPlayerBar ? 30 : 34
                            iconName: repeatMode === 2 ? "repeat-1" : "repeat"
                            visible: !phoneInDock
                            accented: repeatMode > 0
                            iconColor: repeatMode > 0 ? recordRed : textPrimary
                            tooltipText: repeatMode === 2 ? qsTr("Repeat Track") : (repeatMode === 1 ? qsTr("Repeat All") : qsTr("Repeat Off"))
                            onClicked: toggleRepeat()
                        }

                        Item {
                            Layout.preferredWidth: floatingPlayerBar ? 30 : 34
                            visible: phoneInDock
                        }
                    }

                    AudioSeeker {
                        Layout.fillWidth: true
                        Layout.maximumWidth: 580
                        Layout.alignment: Qt.AlignHCenter
                        position: shownPlayer.position
                        duration: shownPlayer.duration
                        playing: shownPlayer.isPlaying
                        waveform: shownPlayer.waveform
                        showRemainingTime: window.showRemainingTime
                        onSeekRequested: posMs => shownPlayer.seek(posMs)
                        onRemainingToggled: val => { window.showRemainingTime = val; appSettings.setValue("player/showRemainingTime", val) }
                    }
                }

                RowLayout {
                    Layout.preferredWidth: dockRow.sideWidth
                    Layout.maximumWidth: dockRow.sideWidth
                    Layout.alignment: Qt.AlignRight
                    spacing: 8

                    ButtonFace {
                        id: dockToolsFace
                        Layout.alignment: Qt.AlignVCenter
                        // In a narrow window the last ones give way: each takes 36, and the song and transport need 512.
                        readonly property int fitting: Math.max(0, Math.floor((dockRow.width - 512) / 36))
                        readonly property var shownButtons: window.playerBarButtons.filter(button => button.shown).slice(0, fitting)
                        visible: shownButtons.length > 0
                        implicitWidth: dockTools.implicitWidth + 8
                        implicitHeight: 42

                        RowLayout {
                            id: dockTools
                            anchors.centerIn: parent
                            spacing: 2

                            Repeater {
                                model: dockToolsFace.shownButtons

                                Loader {
                                    required property var modelData
                                    Layout.alignment: Qt.AlignVCenter
                                    sourceComponent: ({ phone: phoneButton, speakers: speakersButton, lyrics: lyricsButton, queue: queueButton,
                                                        miniPlayer: miniPlayerButton, nowPlaying: nowPlayingButton })[modelData.id]
                                }
                            }
                        }

                        Component {
                            id: phoneButton

                            PressDepthIconButton {
                                readonly property bool phoneConnected: phoneRemote.controllerName !== "" || !!phoneRemote.phonePlayback.name
                                boxSize: 34
                                face: false
                                borderColor: "transparent"
                                iconSize: 17
                                iconName: "smartphone"
                                tint: silverDim
                                tooltipText: phoneInDock ? qsTr("Playing on %1").arg(phonePlayback.name) : phoneRemote.controllerName !== "" ? qsTr("Controlled from %1").arg(phoneRemote.controllerName) : qsTr("Phone Remote")
                                onClicked: phoneRemoteSheet.open()

                                Rectangle {
                                    visible: parent.phoneConnected
                                    x: parent.width / 2 + 3
                                    y: parent.height / 2 - 10
                                    width: 7
                                    height: 7
                                    radius: 3.5
                                    color: recordRed
                                    border.width: 1.5
                                    border.color: capBottom
                                }
                            }
                        }

                        Component {
                            id: speakersButton

                            PressDepthIconButton {
                                boxSize: 34
                                face: false
                                borderColor: "transparent"
                                iconSize: 17
                                iconName: "speaker"
                                tint: speakers.activeId !== "" ? recordRed : silverDim
                                tooltipText: speakers.activeId !== "" ? qsTr("Playing on %1").arg(speakers.activeName) : qsTr("Play On")
                                onClicked: speakersMenu.popupAbove(this)
                            }
                        }

                        Component {
                            id: lyricsButton

                            PressDepthIconButton {
                                enabled: !phoneInDock
                                boxSize: 34
                                face: false
                                borderColor: "transparent"
                                iconSize: 17
                                iconName: "quote"
                                tint: (nowPlayingOpen && nowPlayingMode === "lyrics") ? recordRed : silverDim
                                highlighted: nowPlayingOpen && nowPlayingMode === "lyrics"
                                tooltipText: (nowPlayingOpen && nowPlayingMode === "lyrics") ? qsTr("Hide Lyrics") : qsTr("Lyrics")
                                onClicked: {
                                    if (nowPlayingOpen && nowPlayingMode === "lyrics") {
                                        nowPlayingOpen = false
                                    } else {
                                        nowPlayingMode = "lyrics"
                                        nowPlayingOpen = true
                                    }
                                }
                            }
                        }

                        Component {
                            id: queueButton

                            PressDepthIconButton {
                                enabled: !phoneInDock
                                boxSize: 34
                                face: false
                                borderColor: "transparent"
                                iconSize: 17
                                iconName: "list"
                                tint: (nowPlayingOpen && nowPlayingMode === "queue") ? recordRed : silverDim
                                highlighted: nowPlayingOpen && nowPlayingMode === "queue"
                                tooltipText: (nowPlayingOpen && nowPlayingMode === "queue") ? qsTr("Hide Queue") : qsTr("Queue")
                                onClicked: {
                                    if (nowPlayingOpen && nowPlayingMode === "queue") {
                                        nowPlayingOpen = false
                                    } else {
                                        nowPlayingMode = "queue"
                                        nowPlayingOpen = true
                                    }
                                }
                            }
                        }

                        Component {
                            id: miniPlayerButton

                            PressDepthIconButton {
                                boxSize: 34
                                face: false
                                borderColor: "transparent"
                                iconSize: 17
                                iconName: "pip"
                                tint: silverDim
                                tooltipText: qsTr("Mini Player") + (inAppShortcut("toggleMiniPlayer") ? " (" + inAppShortcut("toggleMiniPlayer") + ")" : "")
                                onClicked: toggleMiniPlayer()
                            }
                        }

                        Component {
                            id: nowPlayingButton

                            PressDepthIconButton {
                                boxSize: 34
                                face: false
                                borderColor: "transparent"
                                iconSize: 17
                                iconName: nowPlayingOpen ? "chevron-down" : "audio-lines"
                                tint: nowPlayingOpen ? recordRed : silverDim
                                highlighted: nowPlayingOpen
                                tooltipText: nowPlayingOpen ? qsTr("Collapse Now Playing") : qsTr("Now Playing Deck")
                                onClicked: nowPlayingOpen = !nowPlayingOpen
                            }
                        }
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        Layout.leftMargin: 2
                        Layout.rightMargin: 4
                        visible: !dockRow.compact
                        width: 1
                        height: 18
                        color: borderSubtle
                    }

                    VolumeControl {
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 135
                        visible: !dockRow.compact
                        enabled: !phoneInDock || phonePlayback.volumePercent >= 0
                        showPercentage: false
                        volume: shownPlayer.volume
                        onVolumeAdjusted: newVol => {
                            setShownVolume(newVol)
                        }
                    }
                }
            }
        }

        TapHandler {
            target: null
            onTapped: function(eventPoint) { window.dismissSearchFocus(eventPoint.position) }
        }
    }

    MenuSurface {
        id: statusToast
        readonly property bool undoable: !!window.statusUndo && window.statusUndoText === window.playlistStatus
        // Above Now Playing, where most queue edits happen.
        z: 600
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: miniPlayerDock.height + miniPlayerDock.anchors.bottomMargin + 16
        width: statusRow.implicitWidth + 36
        height: 44
        radius: height / 2
        visible: opacity > 0
        opacity: window.playlistStatus ? 1 : 0

        Behavior on opacity { NumberAnimation { duration: UiConstants.durationFast } }

        RowLayout {
            id: statusRow
            anchors.centerIn: parent
            spacing: 14

            Label {
                text: window.playlistStatus
                color: textPrimary
                font.family: bodyFont
                font.pixelSize: 13
            }

            SettingButton {
                visible: statusToast.undoable
                implicitHeight: 28
                text: qsTr("Undo")
                onClicked: {
                    const undo = window.statusUndo
                    window.clearStatus()
                    undo()
                    window.showSaveResult()
                }
            }
        }

        Timer {
            id: statusTimer
            interval: statusToast.undoable ? 6000 : 3500
            onTriggered: {
                window.clearStatus()
                window.showSaveResult()
            }
        }
    }

    Loader {
        id: nowPlayingLoader
        anchors.fill: parent
        anchors.margins: windowFrame.maximizedMargin
        z: 500
        // Built in the background so opening later doesn't stall.
        asynchronous: true
        active: (shownPage !== "" || nowPlayingOpen) && !pagesAway
        onLoaded: window.queueRowsPrimed = false
        sourceComponent: Component {
            Rectangle {
                id: nowPlayingOverlay
                readonly property bool audioMeterVisible: nowPlayingOpen && nowPlayingLyricsView.meterVisible
                    && window.visible && window.visibility !== Window.Minimized
                anchors.fill: parent
                color: surfaceDeep
                visible: opacity > 0.001
                opacity: nowPlayingOpen ? 1.0 : 0.0
                layer.enabled: opacity < 0.999 && opacity > 0.001
                layer.smooth: true

        transform: Translate {
            y: nowPlayingOpen ? 0 : 28
            Behavior on y {
                NumberAnimation { duration: UiConstants.durationOverlay; easing.type: UiConstants.easingStd }
            }
        }

        Behavior on opacity {
            NumberAnimation { duration: UiConstants.durationOverlay; easing.type: UiConstants.easingStd }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            acceptedButtons: Qt.AllButtons
            onPressed: mouse => mouse.accepted = true
            onReleased: mouse => mouse.accepted = true
            onClicked: mouse => mouse.accepted = true
            onDoubleClicked: mouse => mouse.accepted = true
            onWheel: wheel => wheel.accepted = true
        }

        Item {
            id: npBackdrop
            readonly property bool moving: window.nowPlayingBackdrop === "moving"
            anchors.fill: parent
            clip: true
            opacity: window.nowPlayingBackdrop === "clean" ? 0.0 : (moving ? 0.9 : 0.35)

            Behavior on opacity {
                NumberAnimation { duration: 240 }
            }

            // Blurred at 240px, as window size keeps several large textures alive.
            Cover {
                visible: !npBackdrop.moving
                anchors.centerIn: parent
                width: 240
                height: 240
                scale: Math.max(parent.width, parent.height) * 1.3 / width
                track: shownPlayer.currentTrack
                keepPreviousArtwork: true
                cacheArtwork: true
                stableSourceSize: 280
                layer.enabled: visible
                layer.smooth: true
                layer.effect: MultiEffect {
                    blurEnabled: true
                    blur: 0.85
                    blurMax: 32
                    saturation: 0.25
                    brightness: -0.25 * artShade
                }
            }

            // Shrunk to 4x4, stretched and blurred; two layers turn opposite ways so colours drift.
            Repeater {
                model: npBackdrop.moving ? 2 : 0

                Item {
                    required property int index
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: index * parent.width * 0.25
                    width: 64
                    height: 64
                    scale: Math.max(parent.width, parent.height) * 1.6 / width
                    opacity: index ? 0.6 : 1.0
                    layer.enabled: true
                    layer.smooth: true
                    layer.effect: MultiEffect {
                        blurEnabled: true
                        blur: 1.0
                        blurMax: 32
                        saturation: 1.0
                        brightness: -0.2 * artShade
                    }

                    Cover {
                        width: 4
                        height: 4
                        scale: 16
                        transformOrigin: Item.TopLeft
                        radius: 0
                        track: shownPlayer.currentTrack
                        keepPreviousArtwork: true
                        cacheArtwork: true
                        layer.enabled: true
                        layer.smooth: true
                    }

                    RotationAnimation on rotation {
                        running: nowPlayingOpen && window.visibility !== Window.Minimized
                        paused: running && !shownPlaying
                        from: index ? 360 : 0
                        to: index ? 0 : 360
                        duration: index ? 140000 : 100000
                        loops: Animation.Infinite
                    }
                }
            }

            // Light text only needs the bottom darkened; dark text needs the whole cover lighter.
            Rectangle {
                anchors.fill: parent
                visible: lightTheme
                color: Qt.alpha(surfaceDeep, 0.5)
            }

            Rectangle {
                anchors.fill: parent
                visible: !lightTheme
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.alpha(surfaceDeep, 0.31) }
                    GradientStop { position: 0.45; color: Qt.alpha(surfaceDeep, npBackdrop.moving ? 0.65 : 0.75) }
                    GradientStop { position: 1.0; color: Qt.alpha(surfaceDeep, npBackdrop.moving ? 0.75 : 0.97) }
                }
            }
        }

        NowPlayingTopBar {
            id: npTopBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            appWindow: window
        }

        Item {
            anchors.top: npTopBar.bottom
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 56
            anchors.rightMargin: 56
            clip: true

            Item {
                id: npLeftColumn
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 32
                anchors.left: parent.left
                width: Math.min(420, Math.round(parent.width * 0.38))

                readonly property int normalArtSize: Math.min(width - 20, Math.min(height * 0.58, 360))
                readonly property int lyricsArtSize: Math.min(width - 20, 320)
                readonly property bool compactPlayerMode: nowPlayingMode === "lyrics" || nowPlayingMode === "queue"
                readonly property int currentArtSize: compactPlayerMode ? lyricsArtSize : normalArtSize
                readonly property int normalArtY: Math.round((height - normalArtSize) / 2)
                readonly property int lyricsArtY: Math.max(10, Math.round((height - (lyricsArtSize + 16 + 160)) / 2))
                readonly property int targetArtY: compactPlayerMode ? lyricsArtY : normalArtY

                // Scaled on the GPU, so art and mask aren't re-laid out every frame.
                Rectangle {
                    id: npArtworkCard
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: npLeftColumn.targetArtY
                    width: npLeftColumn.normalArtSize
                    height: npLeftColumn.normalArtSize
                    transformOrigin: Item.Top
                    scale: npLeftColumn.currentArtSize / Math.max(1, npLeftColumn.normalArtSize)
                    radius: window.albumArtRadius === 0 ? 0 : (window.albumArtRadius <= 8 ? 10 : 22)
                    clip: true
                    color: surfaceCard
                    border.width: 1
                    border.color: "#25FFFFFF"

                    Behavior on y {
                        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
                    }
                    Behavior on scale {
                        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
                    }

                    Cover {
                        anchors.fill: parent
                        track: shownPlayer.currentTrack
                        radius: npArtworkCard.radius
                        keepPreviousArtwork: true
                        cacheArtwork: true
                        liftsTonearm: true
                        // Cover scales it by the pixel ratio.
                        stableSourceSize: 360
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: (nowPlayingMode === "lyrics" || nowPlayingMode === "queue") ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            if (nowPlayingMode === "lyrics" || nowPlayingMode === "queue") {
                                nowPlayingMode = "controls"
                            }
                        }
                        onDoubleClicked: toggleFavorite(shownPlayer.currentTrack.filePath)
                    }
                }

                NowPlayingVisualizer {
                    visible: player.spectrumEnabled
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: npLeftColumn.normalArtY + npLeftColumn.normalArtSize + 20
                    width: npLeftColumn.normalArtSize
                    height: 52
                    style: window.nowPlayingVisualizer
                    levels: player.spectrum
                    playing: player.isPlaying
                    accent: recordRed
                    peakColor: textPrimary
                }

                Item {
                    id: underArtControls
                    y: npLeftColumn.lyricsArtY + npLeftColumn.lyricsArtSize + 16
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(parent.width - 24, 320)
                    height: 160
                    visible: opacity > 0.001
                    opacity: npLeftColumn.compactPlayerMode ? 1.0 : 0.0
                    scale: npLeftColumn.compactPlayerMode ? 1.0 : 0.95

                    Behavior on opacity {
                        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
                    }
                    Behavior on scale {
                        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: shownPlayer.currentTrack.title || qsTr("No Track Selected")
                                color: textStrong
                                font.family: displayFont
                                font.pixelSize: 17
                                font.weight: Font.Bold
                                wrapMode: Text.WordWrap
                                maximumLineCount: 1
                                elide: Text.ElideRight
                            }

                            Label {
                                Layout.fillWidth: true
                                text: {
                                    const track = shownPlayer.currentTrack
                                    if (!track.title && !track.filePath) {
                                        return qsTr("Select a track to start playback")
                                    }
                                    let a = track.artist || "Unknown Artist"
                                    if (track.album) a += " • " + track.album
                                    return a
                                }
                                color: textSecondary
                                font.family: bodyFont
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                                maximumLineCount: 1
                                elide: Text.ElideRight
                            }
                        }

                        AudioSeeker {
                            Layout.fillWidth: true
                            position: shownPlayer.position
                            duration: shownPlayer.duration
                            playing: shownPlayer.isPlaying
                            waveform: shownPlayer.waveform
                            showRemainingTime: window.showRemainingTime
                            onSeekRequested: posMs => shownPlayer.seek(posMs)
                            onRemainingToggled: val => { window.showRemainingTime = val; appSettings.setValue("player/showRemainingTime", val) }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16

                            Item { Layout.fillWidth: true }

                            TransportButton {
                                Accessible.name: qsTr("Shuffle")
                                buttonSize: 32
                                iconName: "shuffle"
                                visible: !phoneInDock
                                accented: player.shuffleEnabled
                                onClicked: toggleQueueShuffle()
                            }

                            TransportButton {
                                Accessible.name: qsTr("Previous track")
                                buttonSize: 38
                                iconName: "skip-back"
                                iconColor: textPrimary
                                onClicked: shownPrevious()
                            }

                            TransportButton {
                                Accessible.name: shownPlaying ? qsTr("Pause") : qsTr("Play")
                                buttonSize: 48
                                iconName: shownPlaying ? "pause" : "play"
                                accented: true
                                iconColor: recordRed
                                onClicked: shownPlayer.togglePlay()
                            }

                            TransportButton {
                                Accessible.name: qsTr("Next track")
                                buttonSize: 38
                                iconName: "skip-forward"
                                iconColor: textPrimary
                                onClicked: shownNext()
                            }

                            TransportButton {
                                Accessible.name: qsTr("Repeat")
                                visible: !phoneInDock
                                buttonSize: 32
                                iconName: repeatMode === 2 ? "repeat-1" : "repeat"
                                accented: repeatMode > 0
                                iconColor: repeatMode > 0 ? recordRed : textPrimary
                                onClicked: toggleRepeat()
                            }

                            Item { Layout.fillWidth: true }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Item { Layout.fillWidth: true }
                            VolumeControl {
                                Layout.preferredWidth: 160
                                volume: shownPlayer.volume
                                onVolumeAdjusted: newVol => setShownVolume(newVol)
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }
                }
            }

            Item {
                id: npRightColumn
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: npLeftColumn.right
                anchors.leftMargin: 48
                anchors.right: parent.right
                clip: true

                NowPlayingDeckControls {
                    id: deckControlsView
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 24, 480)
                    height: 310
                    appWindow: window
                    playerController: shownPlayer
                    visible: opacity > 0.001
                    opacity: nowPlayingMode === "controls" ? 1.0 : 0.0
                    scale: nowPlayingMode === "controls" ? 1.0 : 0.96
                    enabled: nowPlayingMode === "controls"

                    Behavior on opacity {
                        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
                    }
                    Behavior on scale {
                        NumberAnimation { duration: UiConstants.durationEmphasis; easing.type: UiConstants.easingStd }
                    }

                    onRemainingTimeToggled: value => {
                        window.showRemainingTime = value
                        appSettings.setValue("player/showRemainingTime", value)
                    }
                }

                NowPlayingLyricsView {
                    id: nowPlayingLyricsView
                    anchors.fill: parent
                    appWindow: window
                }

                NowPlayingQueueView {
                    appWindow: window
                    playerController: player
                }
            }
        }
            }
        }
    }

    // Kept so it can animate closed.
    Loader {
        property bool used: false
        active: used || lyricSearchOpen
        onLoaded: used = true
        sourceComponent: Component {
            AppDialog {
                id: lyricSearchPopup
                visible: lyricSearchOpen
                maxWidth: 620
                height: lyricCustomEditorOpen
                    ? Math.min(parent.height - 100, 560)
                    : Math.min(parent.height - 100, lyricSearchLoading || lyricSearchResults.length ? 560 : 300)
                padding: 0
                onClosed: {
                    lyricSearchOpen = false
                    lyricsSelectionCallback = null
                }

                contentItem: ColumnLayout {
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        Layout.topMargin: 16
                        Layout.bottomMargin: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                text: lyricSearchLoading ? qsTr("Searching LRCLIB…") : qsTr("Choose lyrics")
                                color: textPrimary
                                font.family: displayFont
                                font.pixelSize: 18
                                font.weight: Font.DemiBold
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !lyricCustomEditorOpen
                                text: (player.currentTrack.title || player.currentTrack.fileName || "") + (player.currentTrack.artist ? " • " + player.currentTrack.artist : "")
                                color: textSecondary
                                font.family: bodyFont
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                        SettingButton {
                            visible: !lyricCustomEditorOpen
                            text: qsTr("Add custom")
                            onClicked: lyricCustomEditorOpen = true
                        }
                        TransportButton {
                            Accessible.name: qsTr("Close lyrics search")
                            buttonSize: 30
                            iconName: "x"
                            onClicked: lyricSearchOpen = false
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        Layout.bottomMargin: 12
                        visible: !lyricCustomEditorOpen

                        RefineTextInput {
                            Layout.fillWidth: true
                            placeholder: qsTr("Track title")
                            text: lyricSearchQuery
                            onEdited: lyricSearchQuery = text
                            onSubmitted: searchLyricsOnline()
                        }
                        TransportButton {
                            Accessible.name: qsTr("Search lyrics online")
                            buttonSize: 36
                            iconName: "search"
                            accented: true
                            onClicked: searchLyricsOnline()
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 18
                        Layout.rightMargin: 18
                        Layout.bottomMargin: 8
                        visible: !lyricCustomEditorOpen && !lyricSearchLoading && lyricSearchResults.length > 0

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("%n version(s) found", "", lyricSearchResults.length)
                            color: accentText
                            font.family: monoFont
                            font.pixelSize: 10
                            font.weight: Font.Bold
                        }
                        Label {
                            text: qsTr("Choose the closest match")
                            color: silverDim
                            font.family: bodyFont
                            font.pixelSize: 10
                        }
                    }

                    AppListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: !lyricCustomEditorOpen && (lyricSearchLoading || lyricSearchResults.length > 0)
                        clip: true
                        visible: !lyricCustomEditorOpen
                        model: lyricSearchResults
                        spacing: 4
                        reuseItems: true
                        ScrollBar.vertical: AutoHideScrollBar {}

                        delegate: Item {
                            width: ListView.view ? ListView.view.width : 0
                            height: 82

                            Rectangle {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                anchors.topMargin: 4
                                anchors.bottomMargin: 4
                                radius: 8
                                color: resultMouse.containsMouse ? surfaceElevated : "transparent"
                                border.width: 0

                                Behavior on color { ColorAnimation { duration: 120 } }

                                Column {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 4

                                    Row {
                                        width: parent.width
                                        spacing: 7
                                        Label { width: parent.width - lyricType.implicitWidth - parent.spacing; text: modelData.title || qsTr("Unknown track"); color: textPrimary; font.family: displayFont; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                        Label { id: lyricType; text: modelData.syncedLyrics ? qsTr("SYNCED") : qsTr("PLAIN"); color: modelData.syncedLyrics ? recordRedHover : textSecondary; font.family: monoFont; font.pixelSize: 9; font.weight: Font.Bold }
                                    }
                                    Label { width: parent.width; text: (modelData.artist || qsTr("Unknown artist")) + (modelData.album ? " • " + modelData.album : ""); color: textSecondary; font.family: bodyFont; font.pixelSize: 11; elide: Text.ElideRight }
                                    Label {
                                        width: parent.width
                                        height: 16
                                        text: parseLrc(modelData.syncedLyrics || modelData.plainLyrics || "").slice(0, 1).map(line => line.text).join("") || (modelData.plainLyrics || "").split(/\r?\n/).filter(line => line.trim().length).slice(0, 1).join("")
                                        color: silverDim
                                        font.family: bodyFont
                                        font.pixelSize: 10
                                        wrapMode: Text.NoWrap
                                        maximumLineCount: 1
                                        elide: Text.ElideRight
                                    }
                                }

                            }
                            PressArea {
                                id: resultMouse
                                anchors.fill: parent
                                name: [modelData.title || qsTr("Unknown track"), modelData.artist, modelData.syncedLyrics ? qsTr("SYNCED") : qsTr("PLAIN")].filter(part => part).join(", ")
                                onClicked: {
                                    const lyrics = modelData.syncedLyrics || modelData.plainLyrics || ""
                                    services.cacheLyrics(player.currentTrack.title || player.currentTrack.fileName || "", player.currentTrack.artist || "", player.currentTrack.album || "", modelData.syncedLyrics || "", modelData.plainLyrics || "", "LRCLIB")
                                    applyLyrics(lyrics, "LRCLIB")
                                    lyricSearchOpen = false
                                }
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        Layout.fillHeight: !lyricCustomEditorOpen && !lyricSearchLoading && lyricSearchResults.length === 0
                        Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                        visible: !lyricCustomEditorOpen && !lyricSearchLoading && lyricSearchResults.length === 0
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("No lyrics found\nTry the track title, or add custom lyrics")
                        color: textSecondary
                        font.family: bodyFont
                        font.pixelSize: 14
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: lyricCustomEditorOpen = true }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: lyricCustomEditorOpen
                        Layout.margins: 18
                        visible: lyricCustomEditorOpen
                        spacing: 12

                        Label {
                            Layout.fillWidth: true
                            text: (player.currentTrack.title || "") + " • " + (player.currentTrack.artist || "")
                            color: textSecondary
                            font.family: bodyFont
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        TextArea {
                            id: lyricCustomInput
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            text: lyricCustomText
                            placeholderText: qsTr("Paste synchronized LRC or plain lyrics…")
                            wrapMode: TextArea.Wrap
                            color: textPrimary
                            font.family: monoFont
                            font.pixelSize: 12
                            selectByMouse: true
                            onTextChanged: lyricCustomText = text
                            background: Rectangle { radius: 10; color: surfaceInput; border.width: 1; border.color: lyricCustomInput.activeFocus ? recordRed : borderSubtle }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: qsTr("Timestamped LRC becomes synced lyrics."); color: silverDim; font.family: bodyFont; font.pixelSize: 11 }
                            SettingButton {
                                text: qsTr("Cancel")
                                onClicked: lyricCustomEditorOpen = false
                            }
                            SettingButton {
                                text: qsTr("Save & apply")
                                primary: true
                                enabled: lyricCustomText.trim().length > 0
                                onClicked: {
                                    const parsed = parseLrc(lyricCustomText)
                                    const synced = parsed.length > 0 && parsed[0].timeMs >= 0
                                    services.cacheLyrics(player.currentTrack.title || player.currentTrack.fileName || "", player.currentTrack.artist || "", player.currentTrack.album || "", synced ? lyricCustomText : "", synced ? "" : lyricCustomText, synced ? "Custom LRC" : "Custom plain")
                                    applyLyrics(lyricCustomText, synced ? "Custom LRC" : "Custom plain")
                                    lyricSearchOpen = false
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    LibraryRefineSheet {
        isOpen: refineSheetOpen
        activeTab: libraryTab
        currentFilter: songFilterMode
        currentSongSort: songSortMetric
        currentArtistSort: artistSortMetric
        currentAlbumSort: albumSortMetric
        currentGenreSort: genreSortMetric
        currentFolderSort: folderSortMetric
        currentSortAscending: {
            if (libraryTab === "songs") return songSortAscending
            if (libraryTab === "artists") return artistSortAscending
            if (libraryTab === "albums") return albumSortAscending
            if (libraryTab === "genres") return genreSortAscending
            return folderSortAscending
        }
        onFilterSelected: function(fId) {
            songFilterMode = fId
        }
        onSortSelected: function(sId) {
            if (libraryTab === "songs") {
                songSortMetric = sId
                songSortAscending = (sId === "duration") ? false : true
            } else if (libraryTab === "artists") {
                artistSortMetric = sId
                artistSortAscending = (sId === "count") ? false : true
            } else if (libraryTab === "albums") {
                albumSortMetric = sId
                albumSortAscending = sId === "album" || sId === "artist"
            } else if (libraryTab === "genres") {
                genreSortMetric = sId
                genreSortAscending = (sId === "count") ? false : true
            } else {
                folderSortMetric = sId
                folderSortAscending = (sId === "count") ? false : true
            }
        }
        onSortDirectionToggled: {
            if (libraryTab === "songs") songSortAscending = !songSortAscending
            else if (libraryTab === "artists") artistSortAscending = !artistSortAscending
            else if (libraryTab === "albums") albumSortAscending = !albumSortAscending
            else if (libraryTab === "genres") genreSortAscending = !genreSortAscending
            else folderSortAscending = !folderSortAscending
        }
        onResetRequested: {
            songFilterMode = "ALL"
            libSearchQuery = ""
            songSortMetric = "title"
            songSortAscending = true
            artistSortMetric = "name"
            artistSortAscending = true
            albumSortMetric = "album"
            albumSortAscending = true
            genreSortMetric = "count"
            genreSortAscending = false
            folderSortMetric = "name"
            folderSortAscending = true
        }
        onClosed: refineSheetOpen = false
    }

    LibraryRefineSheet {
        isOpen: radioRefineOpen
        activeTab: "radio"
        currentRadioSort: radioSortOrder
        currentSortAscending: !radioSortDescending
        radioCountry: radioCountryFilter
        radioLanguage: radioLanguageFilter
        radioTag: radioActiveTag
        onRadioCountrySelected: function(country) { radioCountryFilter = country }
        onRadioLanguageSelected: function(language) { radioLanguageFilter = language }
        onRadioTagSelected: function(tag) {
            radioActiveTag = tag
            refreshRadio()
        }
        onRadioFiltersSubmitted: refreshRadio()
        onSortSelected: function(sort) {
            radioSortOrder = sort
            radioSortDescending = true
            refreshRadio()
        }
        onSortDirectionToggled: {
            radioSortDescending = !radioSortDescending
            refreshRadio()
        }
        onResetRequested: {
            radioCountryFilter = ""
            radioLanguageFilter = ""
            radioActiveTag = "ALL"
            radioSortOrder = "votes"
            radioSortDescending = true
            refreshRadio()
        }
        onClosed: radioRefineOpen = false
    }

    TagScan {
        id: libraryTagScan
    }

    CoverSearchPopup {
        id: coverSearchPopup
        appWindow: window
    }

    property int pairingNotices: 0

    // A request waits a minute. Not raised, as anyone on the network can send one.
    function pointOutPairing() {
        if (phoneRemote.pairingRequest === "" || window.active) return
        if (!inTray) {
            // The taskbar flash can't be stopped once answered elsewhere.
            window.alert(60000)
        } else if (pairingNotices < 3) {
            // So a device can't keep sending them.
            pairingNotices += 1
            tray.showNotification(pairingPrompt.title, pairingPrompt.subtitle)
        }
    }

    ConfirmPopup {
        id: pairingPrompt
        title: phoneRemote.pairingRequestIsGuest ? qsTr("Let %1 add songs?").arg(phoneRemote.pairingRequest)
                                                 : qsTr("Connect %1?").arg(phoneRemote.pairingRequest)
        subtitle: phoneRemote.pairingRequestIsGuest ? qsTr("Party Mode") : qsTr("Only allow phones you own")
        message: phoneRemote.pairingRequestIsGuest
                 ? qsTr("This guest will be able to search your library and add up to 3 songs at a time to Up Next. They can't pause, skip or change anything else.")
                 : (phoneRemote.pairingNumber !== "" ? qsTr("Only allow this if your phone shows %1.").arg(phoneRemote.pairingNumber)
                                                     : qsTr("This phone has an older version of CassetteCat, so there is no number to compare. If your phone does show a number, choose Deny."))
                   + " " + qsTr("It's asking from %1.").arg(phoneRemote.pairingAddress)
                   + "\n\n" + qsTr("This phone will be able to control playback here, sync likes and playlists, and back up to this computer.")
        iconName: "smartphone"
        confirmText: qsTr("Allow")
        cancelText: qsTr("Deny")
        onConfirmed: phoneRemote.answerPairing(true)
        // Not onClosed, which comes after the fade, when another phone may be asking.
        onAboutToHide: phoneRemote.answerPairing(false)
    }

    Connections {
        target: phoneRemote
        function onPairingRequestChanged() {
            if (phoneRemote.pairingRequest !== "") {
                pairingPrompt.open()
                Qt.callLater(window.pointOutPairing)
            } else {
                pairingPrompt.close()
            }
        }
    }

    ConfirmPopup {
        id: playlistImportOffer
        property var playlists: []
        property int listed: 0
        readonly property int count: playlists.filter(playlist => playlist.trackPaths.length > 0).length
        readonly property int found: playlists.reduce((total, playlist) => total + playlist.trackPaths.length, 0)
        title: qsTr("Import %n playlist(s) too?", "", playlists.length)
        subtitle: ""
        message: qsTr("%1 of their %2 songs are in your library. Only those are added, and a playlist here with the same name, other than a smart one, gains the songs it's missing.")
            .arg(found.toLocaleString(Qt.locale(), "f", 0)).arg(listed.toLocaleString(Qt.locale(), "f", 0))
        iconName: "list-music"
        confirmText: qsTr("Import playlists")
        cancelText: qsTr("Skip")
        confirmEnabled: count > 0
        onConfirmed: {
            window.playlists = ImportedPlaylists.withImported(window.playlists, playlists,
                                                       () => Date.now().toString(36) + Math.random().toString(36).slice(2, 6))
            window.playlistStatus = qsTr("Imported %n playlist(s)", "", count)
        }
    }

    ConfirmPopup {
        id: updatePrompt
        property string version: ""
        title: qsTr("Update available")
        subtitle: "CassetteCat v" + version
        message: window.updateReady
            ? qsTr("It installs when you close CassetteCat, or now if you restart. Your library, playlists and settings stay as they are.")
            : qsTr("A new version is ready to download. Your library, playlists and settings stay as they are.")
        iconName: window.updateReady ? "refresh-cw" : "arrow-down"
        confirmText: window.updateReady ? qsTr("Restart and Update") : qsTr("Download")
        cancelText: qsTr("Later")
        onConfirmed: downloadUpdate()
        onClosed: appSettings.setValue("updates/promptedVersion", version)
    }

    readonly property real discordInviteDelayMs: 3 * 24 * 60 * 60 * 1000
    // Later brings it back a week on, twice; Join ends it.
    readonly property int discordInviteTimes: 3
    readonly property real discordInviteAgainMs: 7 * 24 * 60 * 60 * 1000
    property bool discordInviteDue: false

    // Older versions only kept that it was shown, so those get one more ask.
    function discordInviteShown() {
        const offered = appSettings.value("ui/discordInviteOffered", false)
        return Number(appSettings.value("ui/discordInviteShown", offered === true || offered === "true" ? discordInviteTimes - 1 : 0))
    }

    function offerDiscordInvite() {
        if (!discordInviteDue || !window.active || updatePrompt.visible)
            return
        discordInviteDue = false
        // Saved as it opens, so closing over it doesn't bring it back.
        appSettings.setValue("ui/discordInviteShown", discordInviteShown() + 1)
        appSettings.setValue("ui/discordInviteNextAt", Date.now() + discordInviteAgainMs)
        discordInvite.open()
    }

    ConfirmPopup {
        id: discordInvite
        title: qsTr("Join us on Discord")
        subtitle: ""
        message: qsTr("Get help, report bugs, share ideas and show off your setup with other CassetteCat listeners.")
        imageSource: "qrc:/qt/qml/CassetteCat/qml/icons/discord.svg"
        confirmText: qsTr("Join the server")
        cancelText: qsTr("Later")
        closePolicy: Popup.CloseOnEscape
        onConfirmed: {
            Qt.openUrlExternally("https://discord.gg/5Ejyj72uUk")
            appSettings.setValue("ui/discordInviteShown", discordInviteTimes)
        }
        onClosed: if (updatePrompt.version && appSettings.value("updates/promptedVersion", "") !== updatePrompt.version)
            updatePrompt.open()
    }

    // Building it with the window added about 300 ms to startup.
    Loader {
        id: metadataDialog
        active: false
        sourceComponent: Component {
            TrackMetadataDialog { appWindow: window }
        }

        function openFor(track) {
            active = true
            item.openFor(track)
        }

        function openForMany(tracks) {
            active = true
            item.openForMany(tracks)
        }
    }

    WhatsNewSheet {
        id: whatsNewSheet
    }

    // Only a first run needs it; it lists every installed font.
    Loader {
        id: setupSheet
        active: false
        sourceComponent: Component {
            SetupSheet {
                appWindow: window
                onAddFolderRequested: folderDialog.open()
                onRestoreBackupRequested: importBackupDialog.open()
                onFinished: appSettings.setValue("ui/setupDone", true)
            }
        }

        function open() {
            active = true
            item.open()
        }
    }

    Binding {
        target: phoneRemote
        property: "playlists"
        value: {
            window.libraryRevision
            window.favoriteTracks
            window.seenAt
            return window.playlists.map(playlist => Array.isArray(playlist.rules)
                ? Object.assign({}, playlist, { trackPaths: window.smartPlaylistTracks(playlist.rules).map(track => track.filePath) })
                : playlist)
        }
    }

    SpeakersMenu {
        id: speakersMenu
        offlineBlackout: window.offlineBlackout
    }

    Connections {
        target: speakers
        function onMessage(text) { window.playlistStatus = text }
    }

    PhoneRemoteSheet {
        id: phoneRemoteSheet
        remote: phoneRemote
        enabledSetting: svcPhoneRemote
        offlineBlackout: window.offlineBlackout
        onEnableRequested: enabled => svcPhoneRemote = enabled
    }

    AudioDetailsSheet {
        id: audioDetailsSheet
        audioFormat: player.audioFormat
    }

    TrackActionSheet {
        id: trackActionSheet
        appWindow: window
        onOpenMetadataEditor: targetTrack => {
            if (metadataDialog) metadataDialog.openFor(targetTrack || player.currentTrack)
        }
    }
}
