.pragma library

const isText = value => typeof value === "string"
const isObject = value => !!value && typeof value === "object" && !Array.isArray(value)
const isSwitch = value => typeof value === "boolean"
const oneOf = (...choices) => value => choices.includes(value)
const between = (low, high) => value => typeof value === "number" && value >= low && value <= high

// Settings restored by setting the window's property of the same name, which saves it. systemDarkTheme follows
// appTheme, since changing the theme sets it too.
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
    defaultLaunchPage: oneOf("last", "home", "library", "radio", "search", "settings"),
    excludedFolders: value => Array.isArray(value) && value.every(isText),
    resumeQueueOnLaunch: isSwitch,
    miniPlayerAlwaysOnTop: isSwitch,
    autoplayEnabled: isSwitch,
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

function entries(map, isGood) {
    const result = {}
    Object.keys(map).filter(key => isGood(map[key])).forEach(key => result[key] = map[key])
    return result
}

// A backup's usable fields, so a damaged one can't break the app part way through a restore. Null when there are none.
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
    for (const name of ["globalShortcutBindings", "inAppShortcutBindings"])
        if (result[name]) result[name] = entries(result[name], isText)
    const isStation = station => isObject(station) && isText(station.streamUrl)
    if (result.radioFavorites) result.radioFavorites = result.radioFavorites.filter(isStation)
    if (result.radioCustomStations) result.radioCustomStations = result.radioCustomStations.filter(isStation)
    return Object.keys(result).length > 0 ? result : null
}

// Two maps of numbers as one; pick, such as Math.max, settles a key in both.
function combined(mine, theirs, pick) {
    const result = Object.assign({}, mine)
    Object.keys(theirs).forEach(key => result[key] = result[key] === undefined ? theirs[key] : pick(result[key], theirs[key]))
    return result
}
