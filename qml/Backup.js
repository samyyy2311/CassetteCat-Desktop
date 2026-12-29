.pragma library

const isText = value => typeof value === "string"
const isObject = value => !!value && typeof value === "object" && !Array.isArray(value)
const isSwitch = value => typeof value === "boolean"
const oneOf = (...choices) => value => choices.includes(value)
const between = (low, high) => value => typeof value === "number" && value >= low && value <= high

// Restored through the window's same-named property, which saves it. systemDarkTheme follows appTheme.
const settings = {
    accentName: isText,
    customAccentColor: value => isText(value) && /^#([0-9a-f]{6}|[0-9a-f]{8})$/i.test(value),
    albumArtRadius: between(0, 64),
    nowPlayingBackdrop: oneOf("tinted", "moving", "clean"),
    matchPhoneLook: isSwitch,
    seekBarStyle: oneOf("line", "fader", "wavy", "waveform"),
    floatingPlayerBar: isSwitch,
    playerBarGlass: isSwitch,
    playerBarBlur: oneOf("clear", "light", "medium", "strong"),
    appTheme: oneOf("system", "black", "dark", "light"),
    systemDarkTheme: oneOf("black", "dark"),
    showRemainingTime: isSwitch,
    trackDensity: oneOf("comfortable", "compact"),
    showFormatBadges: isSwitch,
    ignoreShortClips: isSwitch,
    shortClipSeconds: between(1, 600),
    defaultLaunchPage: oneOf("last", "home", "library", "radio", "search", "settings"),
    excludedFolders: value => Array.isArray(value) && value.every(isText),
    resumeQueueOnLaunch: isSwitch,
    miniPlayerAlwaysOnTop: isSwitch,
    autoplayEnabled: isSwitch,
    autoplayEverySource: isSwitch,
    crossfadeSeconds: between(0, 12),
    sleepFadeOut: isSwitch,
    volumeLimitEnabled: isSwitch,
    maxVolumePercent: between(1, 100),
    replayGainMode: oneOf("off", "track", "album"),
    closeToTray: isSwitch,
    startMinimizedToTray: isSwitch,
    nowPlayingNotifications: oneOf("off", "minimized", "always"),
    lyricsFontSize: between(8, 96),
    appFont: isText,
    lyricsFont: isText,
    libraryLyricsEnabled: isSwitch,
    lyricsFontWeight: between(100, 900),
    lyricsAlignment: oneOf("left", "center"),
    lyricsActiveStyle: oneOf("accent", "white"),
    preferLocalLyrics: isSwitch,
    offlineBlackout: isSwitch,
    svcLrclib: isSwitch,
    svcRadio: isSwitch,
    svcDeezer: isSwitch,
    svcItunes: isSwitch,
    svcAudiodb: isSwitch,
    svcWiki: isSwitch,
    svcArchive: isSwitch,
    svcDiscord: isSwitch
}

const otherFields = {
    nowPlayingVisualizer: value => isText(value) || isSwitch(value),
    downloadRules: isObject,
    sidebarOrder: Array.isArray,
    sidebarHidden: Array.isArray,
    globalShortcutsEnabled: isSwitch,
    globalShortcutBindings: isObject,
    inAppShortcutBindings: isObject,
    equalizer: isObject,
    equalizerPresets: Array.isArray,
    favoriteTracks: isObject,
    playlists: Array.isArray,
    playCounts: isObject,
    seenAt: isObject,
    radioFavorites: Array.isArray,
    radioCustomStations: Array.isArray,
    homeSections: Array.isArray,
    playerBarButtons: Array.isArray
}

function isPlaylist(item) {
    return isObject(item) && !!item.id && isText(item.id) && !!item.name && isText(item.name)
        && (Array.isArray(item.rules) ? item.rules.every(isText) && (item.trackPaths === undefined || Array.isArray(item.trackPaths))
                                      : Array.isArray(item.trackPaths))
}

function isPreset(item) {
    return isObject(item) && !!item.name && isText(item.name) && Number.isFinite(item.preamp)
        && Array.isArray(item.bands) && item.bands.length === 10 && item.bands.every(Number.isFinite)
}

function entries(map, isGood) {
    const result = {}
    Object.keys(map).filter(key => isGood(map[key])).forEach(key => result[key] = map[key])
    return result
}

// Only usable fields, so a damaged backup can't break a restore halfway. Null when none.
function read(text) {
    let data
    try {
        data = JSON.parse(text)
    } catch (e) {
        return null
    }
    if (!isObject(data)) return null
    const fields = Object.assign({}, settings, otherFields)
    const result = {}
    Object.keys(fields).forEach(name => {
        if (data[name] !== undefined && fields[name](data[name])) result[name] = data[name]
    })
    if (result.playlists) {
        result.playlists = result.playlists.filter(isPlaylist)
        result.playlists.filter(playlist => playlist.trackPaths)
            .forEach(playlist => playlist.trackPaths = playlist.trackPaths.filter(isText))
    }
    if (result.downloadRules) result.downloadRules = entries(result.downloadRules, value => typeof value !== "object")
    if (result.favoriteTracks) result.favoriteTracks = entries(result.favoriteTracks, value => value === true)
    if (result.equalizerPresets) result.equalizerPresets = result.equalizerPresets.filter(isPreset)
    for (const name of ["globalShortcutBindings", "inAppShortcutBindings"])
        if (result[name]) result[name] = entries(result[name], isText)
    const isStation = station => isObject(station) && isText(station.streamUrl)
    if (result.radioFavorites) result.radioFavorites = result.radioFavorites.filter(isStation)
    if (result.radioCustomStations) result.radioCustomStations = result.radioCustomStations.filter(isStation)
    return Object.keys(result).length > 0 ? result : null
}

function combined(mine, theirs, pick) {
    const result = Object.assign({}, mine)
    Object.keys(theirs).forEach(key => result[key] = result[key] === undefined ? theirs[key] : pick(result[key], theirs[key]))
    return result
}

function autoBackupDays(mode, customDays) {
    switch (mode) {
    case "daily": return 1
    case "weekly": return 7
    case "monthly": return 30
    case "custom": return Math.max(1, Math.round(Number(customDays)) || 1)
    default: return 0
    }
}

// A last backup dated after now means the clock went back, so it's taken as due.
function autoBackupDue(mode, customDays, lastAt, now) {
    const days = autoBackupDays(mode, customDays)
    return days > 0 && (!(lastAt > 0) || lastAt > now || now - lastAt >= days * 24 * 60 * 60 * 1000)
}

// Likes, playlists, plays or radio stations, so a library that hasn't loaded or was cleared doesn't replace a good
// backup.
function hasLibraryState(data) {
    const filled = value => !!value && Object.keys(value).length > 0
    return filled(data.favoriteTracks) || filled(data.playlists) || filled(data.playCounts)
        || filled(data.radioFavorites) || filled(data.radioCustomStations)
}

// An empty library is saved only where there's nothing to replace: no earlier backup here, nor one made before, as a
// reinstall forgets when that was.
function skipsEmptyBackup(data, lastAt, backupThere) {
    return !hasLibraryState(data) && (lastAt > 0 || backupThere)
}

// A station address can carry a sign-in, which stays out of backups: before the host, running to the last "@" as a
// password can hold one too, or in the query under a name that means one. Other query parts stay, as some stations
// need theirs to play: a short sid is the stream's number, a longer one a session.
function addressWithoutSignIn(text) {
    if (typeof text !== "string" || !/^[a-z][a-z0-9+.-]*:\/\//i.test(text)) return text
    const signIn = /^(.*(token|secret|password|passwd|pwd|signature|credentials?|username|session(_?id)?)|(.*([_-]|api|access|auth|secret|private|session|stream|user))?key|pass|pw|passphrase|passcode|user|login|auth|authorization|auth[_-]?code|sig|jwt)$/i
    const decoded = raw => {
        try { return decodeURIComponent(raw) } catch (error) { return raw }
    }
    const name = part => decoded(part.split("=")[0])
    const value = part => decoded(part.split("=").slice(1).join("="))
    return text.replace(/^([a-z][a-z0-9+.-]*:\/\/)[^\/?#]*@/i, "$1").replace(/\?([^#]*)/, (whole, query) => {
        const kept = query.split("&").filter(part => !signIn.test(name(part)) && (!/^sid$/i.test(name(part)) || /^\d{1,3}$/.test(value(part))))
        return kept.length ? "?" + kept.join("&") : ""
    })
}

function withoutSignIn(stations) {
    return (stations || []).map(station => {
        const copy = Object.assign({}, station)
        Object.keys(copy).forEach(key => copy[key] = addressWithoutSignIn(copy[key]))
        return copy
    })
}

// Plays and likes are kept by path, which for a station is its address. Two that end up the same are combined.
function rekeyed(map, keyOf, pick) {
    const result = {}
    Object.keys(map || {}).forEach(key => {
        const next = keyOf(key)
        result[next] = result[next] === undefined ? map[key] : pick(result[next], map[key])
    })
    return result
}

function keysWithoutSignIn(map, pick) {
    return rekeyed(map, addressWithoutSignIn, pick)
}

function playlistPaths(playlists, pathOf) {
    return (playlists || []).map(playlist => Array.isArray(playlist.trackPaths)
        ? Object.assign({}, playlist, { trackPaths: playlist.trackPaths.map(pathOf) })
        : playlist)
}

function playlistsWithoutSignIn(playlists) {
    return playlistPaths(playlists, addressWithoutSignIn)
}

// Restored likes, plays, first-seen dates and playlist entries name a station by its cleaned address, which goes back
// to the address of the one station here it stands for. With several that differ, it's left as it is. \p keyOf gives an
// address the form it's kept in.
function signedAddressOf(stations, keyOf = address => address) {
    const byClean = {}
    ;(stations || []).forEach(station => {
        if (!station || typeof station.streamUrl !== "string") return
        const clean = keyOf(addressWithoutSignIn(station.streamUrl))
        const signed = keyOf(station.streamUrl)
        byClean[clean] = byClean[clean] === undefined || byClean[clean] === signed ? signed : null
    })
    return path => byClean[path] || path
}

// A restored station that's one here without its sign-in keeps the address here, so it still plays: the one with the
// same id, else the only one. With several and no id to tell them apart, it's left as it is.
function keepingSignIns(restored, here) {
    return (restored || []).map(station => {
        if (!station) return station
        const mine = (here || []).filter(local => local
            && addressWithoutSignIn(local.streamUrl) === addressWithoutSignIn(station.streamUrl))
        const match = mine.find(local => station.id && local.id === station.id)
            || (new Set(mine.map(local => local.streamUrl)).size === 1 ? mine[0] : null)
        return match ? Object.assign({}, station, { streamUrl: match.streamUrl }) : station
    })
}
