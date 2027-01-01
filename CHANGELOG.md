# Changelog

All notable changes to CassetteCat Desktop are documented in this file.

This project adheres to [Semantic Versioning](https://semver.org/). Each version's notes are grouped by the part of the app they change, in plain words, and say where to find anything new.

## [1.3.2] - 2027-01-01

### Song menu

* Right-click a song and the menu is in groups now: playing, saving, going to the artist or album, and the rest. Play Next has its own icon.

### Installing

* The Windows installer has new pictures.
* If you choose to delete your data when uninstalling on Windows, every saved sign-in goes too.
* The portable Windows copy no longer adds itself to the Start menu.
* On Linux, the install command picks the Flatpak on systems too old for the `.deb`, which needs Ubuntu 24.04 or newer.
* The Linux repositories are ready before a new version is announced, so updating right away works.

## [1.3.1] - 2026-12-30

### Memory

* Closed to the tray, the app holds about half the memory it did.
* A long listening history and covers on high-resolution screens take less memory.

### Autoplay

* Similar Songs From, in Settings > Playback, keeps Autoplay and Instant Mix to the same source as the song, so music from your computer and your server no longer mixes on its own. Choose Everything to mix them. It shows when you're signed in to a server.
* A song you have both on the computer and on a server plays once, from the one you started.

### Fixes

* Opening Search no longer freezes the app.
* Menus and tooltips close once the mouse moves away.
* Songs on a drive that isn't connected are marked, and Autoplay skips them.
* The app asks you to sign in again when a server stops accepting your sign-in.
* The Now Playing background stays still while paused.
* **Mac (beta):** icons should show up now. I haven't been able to check this on a real Mac, so please tell me if any are still missing.

## [1.3.0] - 2026-12-24

### Updates and Mac

* On Windows, copies set up with the installer download new versions and install them when you close CassetteCat. Turn it off in Settings > General & System > Update Automatically. Install 1.3.0 yourself, and the ones after it come on their own.
* **Mac (beta):** CassetteCat now runs on Mac. I haven't been able to try it on a real Mac yet, so expect some rough edges. Please report anything that looks or works wrong.
* On Linux, one command installs CassetteCat, and it updates with your system.
* The `.rpm` for Fedora and similar systems keeps its own libraries to itself, so other apps don't pick them up.

### Sound

* The equalizer in Settings > Sound has an Advanced mode, with up to 10 filters on a curve you can drag. Save your own presets, and keep a separate equalizer for each output.
* Play On in the player bar sends music to DLNA and Cast speakers and TVs on your Wi-Fi.
* A Now Playing Visualizer in three styles, in Settings > Look & Feel.

### Autoplay and queue

* Autoplay adds similar songs when 5 are left, instead of waiting for the queue to end. Songs you add yourself play first.
* Long queues open and change songs faster.

### Library and playlists

* Sort albums by year, duration or date added, and filter songs by Recently added. Playlists, folders and genres have sorting and search too.
* Songs keep their likes, plays and playlists when you move or rename the files.
* Albums with the same title by different artists stay apart.
* Save a playlist to ListenBrainz from its menu.

### Music servers

* Keep liked, most played and recent server songs for offline listening, in Settings > Playback.
* Songs and covers from newer Jellyfin servers play and load again.

### Your phone

* Update the phone app to 1.13.0 too. Both screens show the same number when you pair, and older phone apps may need the pairing code.
* Play Next and Add to Queue on the phone change this computer's queue.
* Likes sync for server songs too, and two phones can be connected at once.
* Turn on Party Mode in Settings > Phone Remote to let guests add songs from their phones.

### Backups and history

* Auto Backup in Settings > Backup & Diagnostics saves to a folder you choose, daily, weekly, monthly or every few days.
* Compare your Rewind year with a friend's, and see On This Day on Home.
* Likes no longer go to Last.fm, as it only accepts plays from this app now.

### Everyday use

* First-run setup can sign in to your server, bring in your history and pair your phone.
* The layout fits your screen on Windows. Change it in Settings > Look & Feel > Interface Size.
* Settings opens much faster, and more of the app works with the keyboard and screen readers.
* Song notifications on Windows show the cover, with Like and Next.
* Many fixes for playback, damaged files, lyrics and tags.

### Thanks to

* @JusttRando for asking for saved equalizer presets (#155), and for reporting lyrics that scrolled behind menus (#153) and songs that didn't reach the queue from the phone (samyyy2311/CassetteCat#197).
* @philibeur for asking for playlists from the phone to find the same songs here, a length for short clips and scanning by hand (#117).
* @Majester for finding why songs didn't play from Jellyfin 12 (samyyy2311/CassetteCat#169).

## [1.2.1] - 2026-12-19

### Linux

* The .deb and .rpm packages install CassetteCat to /opt/cassettecat. Version 1.2.0 put its own copy of Qt in /usr, which could stop other Qt programs, such as the login screen, from starting. Updating to 1.2.1 removes those files.

## [1.2.0] - 2026-12-12

### Look and feel

* Choose a theme in Settings > Look & Feel: System, Midnight, Dark or Light.
* System follows your computer's light and dark mode. Midnight is pitch black and is the new name for Pure Black. Dark is a deep charcoal, and Light has cream pages with dark text.
* Turn on Floating Player Bar in Settings > Look & Feel to float the player bar over the page. Glass Player Bar lets the page show through it, with a Blur Strength choice.
* Pick a seek bar style in Settings > Look & Feel: Line, Fader, Wavy or Waveform, which shows the loud and quiet parts of songs on this computer.
* Leaving full screen no longer flashes the Windows title bar, shrinks the window for a moment or blanks the artwork.

### Album and artist pages

* Album pages have a bigger cover, with Play, Shuffle and a menu up front.
* Artist pages open with the artist's photo across the full width, then Most Played, Recently Added, their albums, singles and appearances, and the biography.
* Filter an album or artist's songs by name, and sort them by title or length.

### Instant Mix

* Right-click any song and choose Instant Mix, or use the Instant Mix button on an album, artist, playlist, genre or folder page.
* It plays songs like the one you started from, and keeps going after the queue runs out.
* Songs on a Subsonic server start with the ones your server says sound alike.

### Playback

* Autoplay picks songs you often play together, and doesn't play the same artist twice in a row.
* Mixes and Autoplay pick from your server's songs too.
* Tracks over 20 minutes, such as mixes and audiobooks, pick up where you left off.
* The player bar has a menu next to the heart, and every song menu can add the song to a playlist.
* A song by more than one artist offers Go to each of them.

### Scrobbling

* Scrobbles made offline are kept, even across restarts, and sent once you're back online.
* Songs you like in your server's own app count as likes here, and are loved on your scrobbling accounts.

### Servers

* Sign in to a Subsonic server with an app key instead of your password, with Use App Key on the Subsonic connect page.

## [1.1.0] - 2026-12-08

### Rewind

* Play any year or month back as a Rewind: pick it on the Rewind tab of the Listening Record and press its button. The Overview plays your whole history.
* It opens on your minutes, with your top album covers and artists running past, then brings each card in with your top songs, artists, albums, highlights, busiest month and genres, with a song from your record playing behind.
* Share any card, save it as a picture or copy it to the clipboard.
* Home offers the year's Rewind from 31 December through January, and last month's from the 2nd to the 15th of the other months, once there's an hour of listening. Play it right there, or save its top songs as a playlist.
* With Windows' "Show animations" turned off, the cards fade instead of moving.

### Listening Record

* Laid out like the phone's, with five tabs. Step through years and months on the Rewind tab, or use Pick dates for any range of days.
* The Overview opens on your minutes listened and a chart of your latest year. Click a month to open it on the Rewind tab.
* Your totals and top lists match the phone's. Top songs and albums count only songs in your library; artists, genres and minutes count every listen.
* Rank songs, artists and albums by plays or by minutes listened.
* New facts: your busiest day, longest run and album count.
* Export every listen as a CSV file, or your plays in ListenBrainz's format, in Settings > Backup & Diagnostics.
* Importing from Apple Music or Spotify can bring their playlists over too. Only the songs in your library are added.
* A large record loads in a few seconds.

### Phone remote

* Play, pause, seek and volume show on the dock as soon as you press them, and pressing play twice no longer repeats the first press.
* Your phone's Up Next follows the queue here as it changes, so tapping a song there plays that song. This needs CassetteCat for Android 1.11.0.

### Speed

* Now Playing opens without a pause, even the first time.
* Lists and grids scroll more smoothly, and the Library does less work while a song plays.

### Other

* A song clicked on an album or artist page plays that album's or artist's songs, not your whole library.
* About in Settings links to the new CassetteCat Discord server.

## [1.0.4] - 2026-12-01

### Listening Record

* Milestones from 100 to 100,000 minutes and plays, as bronze to diamond records, with milestones for the artists you play most. Open Milestones from the Overview to see them all.
* Your current and longest streak, this week's top songs and the hours you listen most.
* Rewind sets a year beside the one before, lists the artists you first played that year, and offers the whole year on one card once it's over.
* Click the big counter to switch between hours and minutes.
* Save any top list, this week, the whole year or a single milestone as an image to share.
* Bring in what you played on Spotify, Apple Music, YouTube Music or ListenBrainz with Import listening history at the top of the Listening Record. Importing again adds nothing twice, and history imported here or on your paired phone reaches the other.
* Genres spelled differently, such as Hip-Hop/Rap and Rap, count as one.
* Clearing the record has moved to Settings > Backup & Diagnostics.

### Library and Home

* Choose an artist's photo yourself from the photo on their page.
* Choose which Home sections show, and their order, in Settings > Look & Feel.
* Restoring a settings backup keeps the playlists you've made since it.

### Servers

* Add an away address for your server, used by itself when the home address doesn't answer. Find it where you connect your server.
* Choose a separate stream quality for metered connections in Settings > Playback.
* Your queue is kept on your Navidrome or Subsonic server, and Home offers to carry on from another device.

### Lyrics

* Lyrics you pick from LRCLIB or write yourself stay picked.
* Lyrics from your own Navidrome or Subsonic server show before searching LRCLIB.

### Scrobbling and Discord

* Sync Likes sends only the loves each account doesn't have yet.
* Discord shows the song and its cover on your profile, with a button to open it on Last.fm.

### Linux

* CassetteCat runs natively on Wayland. Wayland can't keep a window on top, so the mini player's pin is hidden there.

### Fixes

* Turning shuffle on shuffles everything after the current song, and the queue no longer jumps when it reshuffles.
* Daily backups from a phone with a long listening record are no longer refused.

---

## [1.0.3] - 2026-11-26

### Library

* Drag songs, an M3U playlist or a folder from File Explorer onto the window. Songs play, and folders join your library.

### Queue

* Removed a song from the queue by mistake? Undo puts it back for a few seconds.
* Shuffle spreads each artist's songs out, so the same artist rarely plays twice in a row.

### Scrobbling

* Liking a song loves it on your Last.fm, Libre.fm and ListenBrainz accounts.
* Sync Likes, in Settings > Scrobbling, loves the songs you liked before too.

### Look and feel

* Buttons, chips and choices all look the same, and dropdowns and menus share one panel.
* In a narrow window, page tabs fold into a menu instead of running off the edge, and the player bar keeps the song title.
* Messages, such as the result of an import, show again.

### Speed

* CassetteCat starts about a second faster.
* Pages appear once they're ready instead of filling in bit by bit, and Settings opens in under a second.
* Searching no longer freezes for half a second as you type, and resizing the window is smoother.

### Servers

* Jellyfin songs in formats the player can't read now play. The server converts them.
* A Jellyfin or Subsonic address can start with http:// even outside your home network. CassetteCat asks before sending your password unencrypted.

### Fixes

* CassetteCat no longer crashes when it comes back from the system tray or the mini player.
* Music no longer stutters while a page opens or a setting is saved.
* Closing the full player while the mini player is open no longer quits the app.
* Pause no longer gets stuck when you pause while the next song is loading.
* Song counts in the Listening Record are no longer cut short when the window is in the tray or the mini player is open.
* Covers that went blank when the song changed come back, and the queue stays on the current song after shuffling.
* Opening CassetteCat again while it's starting brings its window up instead of doing nothing.
* Buttons and See all links work with the keyboard and screen readers.

---

## [1.0.2] - 2026-10-22

### Fixed
* Music no longer crackles on Windows while you change the system volume.
* The mini player shows its shuffle, repeat, favourite and play icons again.

---

## [1.0.1] - 2026-10-22

### Added
* Search finds songs by a line from their lyrics. Turn on Find Songs by Their Lyrics in Settings > Lyrics to download lyrics for your library in the background, so search has them to look through.
* Smart playlists that fill themselves from rules you pick, the same rules as on the phone.
* Choose which pages the sidebar shows and in what order, in Settings > General & System > Sidebar.
* Pick the app's language in Settings > General & System. It switches at once, without a restart.
* An A to Z bar beside long lists in the Library jumps to a letter.
* Full screen Now Playing, also on F11, and a Moving backdrop that slowly drifts the cover's colours.
* Choose the app font, and a font and weight for lyrics.
* Hold or tap Alt to show the letter that opens each page.

### Changed
* Synced lyrics light up word by word and follow the song more smoothly.
* Settings is grouped more clearly: Appearance is now Look & Feel, and Playback & Audio is split into Sound and Playback. Each setting has an icon that matches what it does.
* Pages are rebuilt each time you open them, and covers use less memory, so the app uses noticeably less RAM.
* A thin loading bar shows while a page or its covers load, instead of empty covers flashing up.
* Previous restarts the song after its first 3 seconds, as on the phone.
* The volume limit turns all playback down instead of capping the slider.

### Fixed
* Bold text across the app now looks bold.
* Some songs never got lyrics from LRCLIB; they now do.
* A Jellyfin or Subsonic search is kept when you come back to its page.
* The list of Settings pages scrolls when the window is short, so the last pages are no longer cut off.

---

## [1.0.0] - 2026-10-15

### Added
* Library Health in Settings. Fix Tags checks every song, or the ones you select, with MusicBrainz in the background, and lists the song details and album covers it would fix. Nothing changes until you review the lists and click Apply.
* Library Health also finds duplicate songs, keeps the best copy, and moves the copies you pick to the Recycle Bin.
* Fill from MusicBrainz in the tag editor, and Edit Metadata in every song's right-click menu.
* Covers you pick are also saved into the music files, so File Explorer and other players show them. A switch under the cover search turns this off.
* Search in Settings, in the title bar or with Ctrl+F.
* Disconnect in the Phone Remote window, so the phone and the computer each play their own music. They stay paired.

### Changed
* Liking a Subsonic or Jellyfin song likes it on the server too.
* System Default follows Windows' default output, and a chosen output that's unplugged plays on the default until it's back.
* Network & Services calls the Cover Art Archive switch MusicBrainz, since it also looks up song details.
* Scrobbling settings say why ListenBrainz refused your listens, such as an email address that isn't verified yet.
* The macOS app is in development, so this release doesn't include it.

### Fixed
* Previous goes back to the song you heard after turning shuffle off, Play Next keeps its place, and Autoplay no longer turns shuffle off.
* No more silence after resuming when the audio output dropped while paused, such as after moving music to the phone.
* Maximizing works with the mini player open, the window corners are square while maximized, and hovered covers aren't cut off on artist pages and in search.

---

## [0.9.0] - 2026-10-09

### Added
* Your phone can browse this computer's music and play it, on the computer or streamed to the phone.
* The player bar shows what your phone is playing and controls it. Play Here moves the song to the computer, and music plays on one device at a time.
* Phone Remote has its own page in Settings, with the pairing code and a list of paired phones you can remove.
* One Listening Record with your phone: plays count the same way on both, songs you skip still add listening time, and a Sync button brings them together.
* A ten-band equalizer with AutoEq correction for your headphones.
* Last.fm scrobbling, alongside ListenBrainz and Libre.fm.
* Search shows matching artists and albums, remembers your recent searches, and can play or shuffle every result.
* A short setup when you first open the app, to choose your music folder and colours.
* Windows: Snap Layouts on the maximize button, rounded window corners, and play controls in the taskbar preview.
* macOS: media keys and Now Playing in Control Center.
* The Windows installer can start CassetteCat when you sign in, and asks before deleting your settings and Listening Record on uninstall.

### Changed
* Songs play back to back with no gap, and changing songs fades briefly instead of cutting.
* Buttons and choices look the same throughout the app, and the player bar is calmer.
* The Listening Record names months Jan, Feb, Mar instead of single letters.
* Lossless audio is called Lossless rather than Lossless Uncompressed.

### Fixed
* The app no longer uses CPU while idle because of hidden loading bars.

---

## [0.8.1] - 2026-10-08

### Added
* **macOS**: A universal app for Apple silicon and Intel Macs, shipped as a disk image. Passwords are kept in the Keychain. The app is not notarized yet.
* **Linux ARM64**: `.AppImage`, `.deb`, `.rpm` and `.tar.gz` packages for ARM64 alongside x86_64.
* **Audio quality badge**: Now Playing shows Hi-Res Lossless, Lossless or the codec under the artist. Click it for the format, sample rate, bit depth, bitrate and encoding, matching the Android app.
* **Publisher details**: The Windows executable, macOS bundle and Linux listing name CaffeineLabs as the publisher. Settings, Credits & Legal shows the version, website and privacy policy.
* The Microsoft Store package is attached to each GitHub release.

### Changed
* Uses less memory: about 500 MB instead of 720 MB on Home, and about 10-20 MB while hidden in the tray instead of about 500 MB (as shown in Task Manager).
* Downloaded covers are stored at up to 1536 px instead of full size, and covers already cached are shrunk in the background. The covers folder takes well under half the space, with no visible change.
* The mini player's controls match the main player bar, with tooltips and keyboard focus.
* Home shows a loading bar while it builds, like the other pages.
* Grey and accent-colored text meets WCAG AA contrast on every surface.

### Fixed
* Clicking the mini player's taskbar button minimizes it.
* The playing song's cover is shown at full resolution instead of a stretched 512 px copy, and the phone remote shows covers for queued songs again.
* The README and installer no longer mention gapless playback, which the app does not have.

---

## [0.8.0] - 2026-10-05

### Added
* **Phone Remote & Wi-Fi Sync**: Pair with CassetteCat for Android on your local network. Handoff playback with queue and position, send songs to play next between devices, keep likes and playlists in sync, and receive daily backups from the phone.
* **Batch Tag Editing**: Select multiple tracks in the library to edit artist, album, genre, year, disc number, and comment simultaneously. Only modified fields are written to files.
* **Track Crossfade**: Configurable 3, 6, or 10-second crossfades between tracks using dual playback engines while preserving ReplayGain levels.
* **Tap-to-Sync Lyrics**: Interactive timing tool in the lyrics view. Tap Space or click lines along with playback to stamp timestamps and save synced lyrics directly to audio tags.
* **Smart Autoplay**: Continues playback when the queue ends by queuing tracks with shared genre, artist, or era rather than purely random library shuffling.
* **Startup Update Check**: Checks GitHub Releases once daily on launch for new versions with a dismissible prompt.
* **Microsoft Store Packaging**: Build pipeline support for generating unsigned MSIX packages for Windows Partner Center distribution.

### Changed
* Sent cover art to paired phones at up to 1440 px for high-density phone displays.
* Restricted phone pairing to the local route address to avoid advertising virtual machine or hotspot adapters.
* Autoplay skips tracks that were recently queued or played.
* Outgoing track volume follows master slider changes during crossfades.

### Fixed
* Addressed potential queue index staleness during phone remote reorder commands.
* Fixed seek requests dropped while audio files were still opening.

---

## [0.7.5] - 2026-09-26

### Added
* **Rewind Overhaul**: Redesigned listening recap with interactive monthly charts, top artists, top albums with artwork, and total listening time breakdown.
* **Track Action Sheet**: Access artist details, album view, cover search, and queue actions directly by clicking the artist name in Now Playing.
* **Smooth View Transitions**: Added directional slide and fade animations when navigating between pages, albums, artists, and detail sheets.

### Changed
* **Queue Performance**: Reworked queue model to perform in-place insertions, removals, and moves instead of rebuilding the list on every track change.
* Unified artist credit splitting rules across local library, Jellyfin, and Subsonic so counts match across views.
* Large album covers are extracted from files at full resolution instead of scaling up from 512 px thumbnails.

### Fixed
* Prevented volume adjustments when scrolling on areas of Now Playing outside the volume slider.
* Fixed issue where Discord Rich Presence kept displaying the previous track after quick track skips.
* Cached failed server artwork downloads are now retried on a cooldown instead of permanently falling back to the vinyl placeholder.
* Fixed numeric settings losing fractional values on restore.
* Prevented maximized window state from being lost on launch on Windows.

---

## [0.7.0] - 2026-09-26

### Changed
* Unified version declarations across CMake, application settings, Linux metainfo, and installer scripts.
* Updated store listing screenshots and documentation.

---

## [0.6.0] - 2026-09-24

### Added
* **Discord Rich Presence**: Broadcasts current track, artist, album, and playback state via local Discord IPC socket.
* **ReplayGain Normalization**: Automatic gain adjustment from embedded track and album peak/gain tags.
* **Linux MPRIS 2**: Native D-Bus interface for system media control and lock-screen integration on Linux desktops.
* **Listening Record Recaps**: Added yearly summary cards and play count milestones.

### Changed
* Optimized smooth scrolling and thumbnail rendering across large library collections.

---

## [0.5.1] - 2026-08-20

### Added
* **Secure Linux Credential Storage**: Migrated server login storage to FreeDesktop Secret Service via `libsecret`.
* Windows Inno Setup installer automation.
* Flatpak manifest validation in continuous integration.

---

## [0.5.0] - 2026-08-10

### Added
* Initial public desktop release of CassetteCat.
* Local library scanning with embedded ID3, FLAC, and MP4 tag extraction via TagLib.
* Subsonic and Jellyfin server streaming support.
* Internet radio tuning via Radio Browser.
* Synchronized lyrics integration via LRCLIB.
* Scrobbling support for ListenBrainz and Libre.fm.
* Compact mini player mode.
* Offline Blackout Mode to disable external network access.
