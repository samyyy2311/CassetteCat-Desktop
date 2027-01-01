cmake_minimum_required(VERSION 3.24)
project(CassetteCat VERSION 1.3.2 LANGUAGES CXX)

set(CASSETTECAT_PACKAGE_VERSION "${PROJECT_VERSION}" CACHE STRING "Version used by installers and Linux packages")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.10 REQUIRED COMPONENTS Quick QuickControls2 Multimedia Concurrent QuickEffects Network Widgets LinguistTools)
# Qt's own copy of zlib, or the system's where Qt was built on that.
find_package(Qt6 OPTIONAL_COMPONENTS ZlibPrivate QUIET)
if(TARGET Qt6::ZlibPrivate)
    set(zlibTarget Qt6::ZlibPrivate)
else()
    find_package(ZLIB REQUIRED)
    set(zlibTarget ZLIB::ZLIB)
endif()
# Makes the phone remote's TLS certificate.
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
if(UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
endif()

qt_standard_project_setup(REQUIRES 6.10)

set(CassetteCat_PLATFORM_SOURCES)
if(WIN32)
    configure_file(src/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
    list(APPEND CassetteCat_PLATFORM_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
endif()
if(UNIX AND NOT APPLE)
    list(APPEND CassetteCat_PLATFORM_SOURCES src/mpris_adaptor.h src/mpris_adaptor.cpp src/portal_shortcuts.h src/portal_shortcuts.cpp)
endif()
if(APPLE)
    enable_language(OBJCXX)
    list(APPEND CassetteCat_PLATFORM_SOURCES src/macos_now_playing.h src/macos_now_playing.mm)
    set_source_files_properties(src/macos_now_playing.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
endif()

qt_add_executable(CassetteCat
    src/main.cpp
    src/app_paths.h
    src/self_check.h
    src/app_paths.cpp
    src/app_settings.h
    src/app_settings.cpp
    src/audio_metadata.h
    src/audio_metadata.cpp
    src/image_cache.h
    src/image_cache.cpp
    src/library_scanner.h
    src/library_scanner.cpp
    src/library_controller.h
    src/library_controller.cpp
    src/library_listening.cpp
    src/listening_import.h
    src/listening_import.cpp
    src/lyrics_store.h
    src/lyrics_store.cpp
    src/audio_pipeline.h
    src/audio_pipeline.cpp
    src/player_controller.h
    src/player_controller.cpp
    src/services_controller.h
    src/services_controller.cpp
    src/services_lyrics.cpp
    src/services_artist.cpp
    src/services_scrobble.cpp
    src/services_covers.cpp
    src/services_tags.cpp
    src/credential_vault.h
    src/credential_vault.cpp
    src/discord_presence.h
    src/discord_presence.cpp
    src/remote_control.h
    src/remote_control.cpp
    src/remote_tls.cpp
    src/streaming.h
    src/streaming.cpp
    src/streaming_library.cpp
    src/streaming_downloads.cpp
    src/local_http.cpp
    src/stream_relay.cpp
    src/speakers.cpp
    src/cast_session.cpp
    src/remote_track_model.h
    src/remote_track_model.cpp
    src/streaming_protocols.h
    src/streaming_protocols.cpp
    src/smtc_controller.h
    src/smtc_controller.cpp
    src/mpris_controller.h
    src/mpris_controller.cpp
    src/tray_controller.h
    src/tray_controller.cpp
    src/window_frame.h
    src/window_frame.cpp
    src/global_shortcut_controller.h
    src/global_shortcut_controller.cpp
    src/network_requests.h
    ${CassetteCat_PLATFORM_SOURCES}
)
if(MINGW)
    target_compile_options(CassetteCat PRIVATE -Wa,-mbig-obj)
endif()
if(WIN32)
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/app.rc" APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/cassettecat_icon.ico"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest"
    )
endif()

set_source_files_properties(qml/UiConstants.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(CassetteCat
    URI CassetteCat
    VERSION 1.0
    QML_FILES
        qml/UiConstants.qml
        qml/Main.qml
        qml/NowPlayingDeckControls.qml
        qml/NowPlayingTopBar.qml
        qml/NowPlayingVisualizer.qml
        qml/NowPlayingLyricsView.qml
        qml/NowPlayingQueueView.qml
        qml/QueueTrackRow.qml
        qml/QueueModel.qml
        qml/TrackContextMenu.qml
        qml/PlaylistPickerMenu.qml
        qml/TrackMetadataDialog.qml
        qml/ExpandableSearchBar.qml
        qml/LucideIcon.qml
        qml/LyricsList.qml
        qml/HoverMarqueeLabel.qml
        qml/TransportButton.qml
        qml/PressDepthIconButton.qml
        qml/AudioSeeker.qml
        qml/VolumeControl.qml
        qml/Cover.qml
        qml/CoverFrame.qml
        qml/VinylFallback.qml
        qml/AppToolTip.qml
        qml/SongRow.qml
        qml/TrackTitles.js
        qml/PlaybackTime.js
        qml/QueueOrder.js
        qml/ImportedPlaylists.js
        qml/LibraryTidy.js
        qml/LikesSync.js
        qml/Backup.js
        qml/TagScan.qml
        qml/SettingsLibraryHealthSection.qml
        qml/LyricsText.js
        qml/AutoEqProfiles.js
        qml/SongCard.qml
        qml/ArtistCard.qml
        qml/AlbumCard.qml
        qml/CatalogDetail.qml
        qml/ArtistDetailBody.qml
        qml/AlbumDetailBody.qml
        qml/AppFlickable.qml
        qml/AppGridView.qml
        qml/AppListView.qml
        qml/CardBase.qml
        qml/ButtonBase.qml
        qml/ButtonFace.qml
        qml/MenuHighlight.qml
        qml/MenuSurface.qml
        qml/ColorSwatch.qml
        qml/DialogHeader.qml
        qml/EnterAnimation.qml
        qml/CategoryCard.qml
        qml/HomeSectionHeader.qml
        qml/HomePage.qml
        qml/ListeningRecordPage.qml
        qml/ListeningRecordPoster.qml
        qml/ListeningHistoryImport.qml
        qml/MilestonesPage.qml
        qml/MilestoneRecord.qml
        qml/Milestones.js
        qml/RecordCards.js
        qml/RecordPeriods.js
        qml/TapeCounter.qml
        qml/RecordLoading.qml
        qml/RecordDatePicker.qml
        qml/LevelMeter.qml
        qml/ArtistPhoto.qml
        qml/BackHeader.qml
        qml/DialogText.qml
        qml/LibraryPage.qml
        qml/LibraryPlaylistsView.qml
        qml/HomeTrackShelf.qml
        qml/SearchPage.qml
        qml/RadioPage.qml
        qml/RemoteServerPage.qml
        qml/ServerConnectForm.qml
        qml/JellyfinPage.qml
        qml/SubsonicPage.qml
        qml/NavItem.qml
        qml/OverlineLabel.qml
        qml/SectionLabel.qml
        qml/LibraryRefineSheet.qml
        qml/BottomSheet.qml
        qml/AudioDetailsSheet.qml
        qml/PhoneRemoteSheet.qml
        qml/SpeakersMenu.qml
        qml/SetupSheet.qml
        qml/WhatsNewSheet.qml
        qml/TrackActionSheet.qml
        qml/RefineTextInput.qml
        qml/EmptyState.qml
        qml/LoadingBar.qml
        qml/AutoHideScrollBar.qml
        qml/IndexRail.qml
        qml/SettingsNavigationItem.qml
        qml/SettingCard.qml
        qml/SettingRow.qml
        qml/SettingSwitch.qml
        qml/SettingSegmentedControl.qml
        qml/SettingChoiceGroup.qml
        qml/SettingButton.qml
        qml/AppDialog.qml
        qml/AppMenuItem.qml
        qml/AppMenuSeparator.qml
        qml/ConfirmPopup.qml
        qml/FilterChip.qml
        qml/PageTabs.qml
        qml/PressArea.qml
        qml/PageToolbar.qml
        qml/SeeAllLink.qml
        qml/SettingColorPicker.qml
        qml/SettingDivider.qml
        qml/SettingsPathList.qml
        qml/SettingsLibrarySection.qml
        qml/SettingsAppearanceSection.qml
        qml/SettingsPlaybackSection.qml
        qml/SettingsSoundSection.qml
        qml/SettingsEqualizerCard.qml
        qml/SettingsShortcutsSection.qml
        qml/SettingsDesktopSection.qml
        qml/SettingsLyricsSection.qml
        qml/SettingsScrobbleSection.qml
        qml/CoverSearchPopup.qml
        qml/SettingsNetworkSection.qml
        qml/SettingsPhoneRemoteSection.qml
        qml/SettingsBackupSection.qml
        qml/ShortcutCaptureField.qml
        qml/ShortcutDefinitions.qml
        qml/SettingsPage.qml
        qml/CreditsView.qml
        qml/AutoScroller.qml
        qml/MiniPlayerWindow.qml
        qml/MiniPlayerArtView.qml
        qml/MiniPlayerQueueView.qml
        qml/MiniPlayerSubpageHeader.qml
        qml/MiniPlayerLyricsView.qml
        qml/MiniPlayerVolumePill.qml
        qml/MiniPlayerControls.qml
    RESOURCES
        CHANGELOG.md
        qml/icons/download.svg
        qml/icons/external-link.svg
        qml/icons/check.svg
        qml/icons/share-2.svg
        qml/icons/calendar-days.svg
        qml/icons/folder-input.svg
        qml/icons/pencil.svg
        qml/icons/globe.svg
        qml/icons/info.svg
        qml/icons/shield.svg
        qml/icons/refresh-cw.svg
        qml/icons/smartphone.svg
        qml/icons/laptop.svg
        qml/icons/a-large-small.svg
        qml/icons/align-left.svg
        qml/icons/bell.svg
        qml/icons/blend.svg
        qml/icons/bold.svg
        qml/icons/file-audio.svg
        qml/icons/file-text.svg
        qml/icons/file-spreadsheet.svg
        qml/icons/image.svg
        qml/icons/languages.svg
        qml/icons/monitor-down.svg
        qml/icons/moon.svg
        qml/icons/palette.svg
        qml/icons/save.svg
        qml/icons/server.svg
        qml/icons/speaker.svg
        qml/icons/wifi-off.svg
        qml/icons/compass.svg
        qml/icons/sliders-horizontal.svg
        qml/icons/grid-2x2.svg
        qml/icons/rotate-ccw.svg
        qml/icons/arrow-up-down.svg
        qml/icons/clock.svg
        qml/icons/arrow-up.svg
        qml/icons/arrow-down.svg
        qml/icons/folder.svg
        qml/icons/house.svg
        qml/icons/library.svg
        qml/icons/logo.svg
        qml/icons/music.svg
        qml/icons/pause.svg
        qml/icons/play.svg
        qml/icons/radio.svg
        qml/icons/search.svg
        qml/icons/settings.svg
        qml/icons/shuffle.svg
        qml/icons/skip-back.svg
        qml/icons/skip-forward.svg
        qml/icons/upload.svg
        qml/icons/volume-1.svg
        qml/icons/volume-2.svg
        qml/icons/volume-x.svg
        qml/icons/heart.svg
        qml/icons/disc.svg
        qml/icons/headphones.svg
        qml/icons/mic.svg
        qml/icons/audio-lines.svg
        qml/icons/repeat.svg
        qml/icons/repeat-1.svg
        qml/icons/more-vertical.svg
        qml/icons/list.svg
        qml/icons/link.svg
        qml/icons/list-music.svg
        qml/icons/quote.svg
        qml/icons/chevron-down.svg
        qml/icons/chevron-up.svg
        qml/icons/chevron-left.svg
        qml/icons/chevron-right.svg
        qml/icons/eye.svg
        qml/icons/eye-off.svg
        qml/icons/x.svg
        qml/icons/panel-left.svg
        qml/icons/pin.svg
        qml/icons/pip.svg
        qml/icons/plug.svg
        qml/icons/log-out.svg
        qml/icons/key-round.svg
        qml/icons/keyboard.svg
        qml/icons/fast-forward.svg
        qml/icons/rewind.svg
        qml/icons/command.svg
        qml/icons/maximize-2.svg
        qml/icons/minimize-2.svg
        qml/icons/type.svg
        qml/icons/square.svg
        qml/icons/copy.svg
        qml/icons/minus.svg
        qml/icons/plus.svg
        qml/icons/jellyfin.svg
        qml/icons/subsonic.svg
        qml/icons/lrclib.svg
        qml/icons/deezer.svg
        qml/icons/discord.svg
        qml/icons/theaudiodb.svg
        qml/icons/wikipedia.svg
        qml/icons/musicbrainz.svg
        qml/icons/archive.svg
        qml/icons/listenbrainz.svg
        qml/icons/librefm.svg
        qml/icons/lastfm.svg
        qml/icons/github.svg
        qml/icons/autoeq.svg
        qml/icons/ibm.svg
        qml/icons/gpl.svg
        qml/icons/simpleicons.svg
        qml/icons/lucide.svg
        assets/01-orange-headphones.png
        assets/02-black-cat-cassette.png
        assets/cassettecat_icon.png
        assets/cassettecat_icon.ico
        assets/03-cream-cassette-hug.png
        assets/04-gray-dancing-headphones.png
        assets/06-calico-player.png
        assets/vinyl_label.png
        assets/vinyl_record.png
        assets/vinyl_tonearm.png
        fonts/space_grotesk_light.ttf
        fonts/space_grotesk_regular.ttf
        fonts/space_grotesk_medium.ttf
        fonts/space_grotesk_semibold.ttf
        fonts/space_grotesk_bold.ttf
        fonts/ibm_plex_sans_regular.ttf
        fonts/ibm_plex_sans_medium.ttf
        fonts/ibm_plex_sans_semibold.ttf
        fonts/ibm_plex_sans_bold.ttf
        fonts/ibm_plex_mono_regular.ttf
        fonts/ibm_plex_mono_semibold.ttf
        fonts/silkscreen_regular.ttf
)

# Translations come from Weblate as translations/cassettecat_<language>.ts. cassettecat_en.ts lists every string for
# Weblate and holds the English plural forms. `cmake --build <dir> --target update_translations` refreshes the files
# from the code.
# The changelog is bundled for the What's New sheet, but it isn't code to scan for strings.
set_property(TARGET CassetteCat APPEND PROPERTY QT_EXCLUDE_SOURCES_FROM_TRANSLATION CHANGELOG.md)
file(GLOB CASSETTECAT_TS_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/translations/cassettecat_*.ts")
qt_add_translations(CassetteCat
    SOURCE_TARGETS CassetteCat
    TS_FILES ${CASSETTECAT_TS_FILES}
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none
)
# Settings offers a language once at least 70% of it is translated, so picking one doesn't leave the app largely in
# English. Weblate keeps every file current either way.
set(CASSETTECAT_OFFERED_LANGUAGES "")
foreach(TS_FILE IN LISTS CASSETTECAT_TS_FILES)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TS_FILE}")
    get_filename_component(LANGUAGE "${TS_FILE}" NAME_WE)
    string(REPLACE "cassettecat_" "" LANGUAGE "${LANGUAGE}")
    file(STRINGS "${TS_FILE}" ALL_STRINGS REGEX "<translation")
    file(STRINGS "${TS_FILE}" OPEN_STRINGS REGEX "<translation type=\"unfinished\"")
    list(LENGTH ALL_STRINGS TOTAL)
    list(LENGTH OPEN_STRINGS OPEN)
    math(EXPR DONE_TENTHS "(${TOTAL} - ${OPEN}) * 10")
    math(EXPR NEEDED_TENTHS "${TOTAL} * 7")
    if(LANGUAGE STREQUAL "en" OR (TOTAL GREATER 0 AND DONE_TENTHS GREATER_EQUAL NEEDED_TENTHS))
        list(APPEND CASSETTECAT_OFFERED_LANGUAGES "${LANGUAGE}")
    endif()
endforeach()
list(JOIN CASSETTECAT_OFFERED_LANGUAGES "," CASSETTECAT_OFFERED_LANGUAGES)
set_source_files_properties(src/app_settings.cpp PROPERTIES
    COMPILE_DEFINITIONS "CASSETTECAT_OFFERED_LANGUAGES=\"${CASSETTECAT_OFFERED_LANGUAGES}\"")

include(CTest)
option(CASSETTECAT_BUILD_TESTING "Build CassetteCat tests" ON)
if(CASSETTECAT_BUILD_TESTING AND BUILD_TESTING)
    enable_testing()
endif()
set(CASSETTECAT_TAGLIB_SOURCE_DIR "" CACHE PATH "Use a local TagLib source checkout")
if(CASSETTECAT_TAGLIB_SOURCE_DIR AND NOT EXISTS "${CASSETTECAT_TAGLIB_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "CASSETTECAT_TAGLIB_SOURCE_DIR must contain TagLib's CMakeLists.txt")
endif()
set(CASSETTECAT_TAGLIB_BUILD_TESTING "${BUILD_TESTING}")
set(CASSETTECAT_TAGLIB_BUILD_EXAMPLES "${BUILD_EXAMPLES}")
set(CASSETTECAT_BUILD_SHARED_LIBS "${BUILD_SHARED_LIBS}")
set(CASSETTECAT_TAGLIB_AUTOMOC "${CMAKE_AUTOMOC}")
set(CASSETTECAT_TAGLIB_WARN_DEPRECATED "${CMAKE_WARN_DEPRECATED}")

include(FetchContent)
FetchContent_Declare(
    taglib
    GIT_REPOSITORY https://github.com/taglib/taglib.git
    GIT_TAG deadc2990767dfbda0701e0ab35fdeea653db08f # v2.3.2
)
if(CASSETTECAT_TAGLIB_SOURCE_DIR)
    set(FETCHCONTENT_SOURCE_DIR_TAGLIB "${CASSETTECAT_TAGLIB_SOURCE_DIR}")
endif()
set(BUILD_TESTING OFF)
set(BUILD_EXAMPLES OFF)
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_WARN_DEPRECATED OFF)
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME taglib-devel)
FetchContent_MakeAvailable(taglib)
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME runtime)
set(CMAKE_AUTOMOC "${CASSETTECAT_TAGLIB_AUTOMOC}")
set(CMAKE_WARN_DEPRECATED "${CASSETTECAT_TAGLIB_WARN_DEPRECATED}")
set(BUILD_TESTING "${CASSETTECAT_TAGLIB_BUILD_TESTING}")
set(BUILD_EXAMPLES "${CASSETTECAT_TAGLIB_BUILD_EXAMPLES}")
set(BUILD_SHARED_LIBS "${CASSETTECAT_BUILD_SHARED_LIBS}")
if(TARGET tag)
    set_target_properties(tag PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
endif()

target_link_libraries(CassetteCat PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Multimedia Qt6::Concurrent Qt6::QuickEffects Qt6::Network Qt6::Widgets ${zlibTarget} tag OpenSSL::Crypto)
if(UNIX AND NOT APPLE)
    target_link_libraries(CassetteCat PRIVATE PkgConfig::LIBSECRET Qt6::DBus)
    target_compile_definitions(CassetteCat PRIVATE CASSETTECAT_HAVE_LIBSECRET=1 CASSETTECAT_HAVE_DBUS=1)
endif()
if(WIN32)
    target_compile_definitions(CassetteCat PRIVATE NOMINMAX)
    target_link_libraries(CassetteCat PRIVATE dwmapi ole32 shell32 runtimeobject)
    get_filename_component(windowsSdkRoot
        "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]"
        ABSOLUTE
    )
    file(GLOB cppWinrtIncludeDirs "${windowsSdkRoot}/Include/*/cppwinrt")
    if(NOT cppWinrtIncludeDirs)
        message(FATAL_ERROR "C++/WinRT headers are required to build CassetteCat on Windows")
    endif()
    list(SORT cppWinrtIncludeDirs COMPARE NATURAL ORDER DESCENDING)
    list(GET cppWinrtIncludeDirs 0 cppWinrtIncludeDir)
    if(NOT EXISTS "${cppWinrtIncludeDir}/winrt/base.h")
        message(FATAL_ERROR "C++/WinRT headers are required to build CassetteCat on Windows")
    endif()
    set_source_files_properties(src/smtc_controller.cpp src/tray_controller.cpp PROPERTIES
        INCLUDE_DIRECTORIES
        "${cppWinrtIncludeDir}"
    )
    add_custom_command(TARGET CassetteCat POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:Qt6::Widgets>"
            "$<TARGET_FILE_DIR:CassetteCat>"
    )
endif()
target_include_directories(CassetteCat PRIVATE
    ${taglib_SOURCE_DIR}
    ${taglib_SOURCE_DIR}/taglib
    ${taglib_SOURCE_DIR}/taglib/toolkit
    ${taglib_SOURCE_DIR}/taglib/mpeg
    ${taglib_SOURCE_DIR}/taglib/mpeg/id3v2
    ${taglib_SOURCE_DIR}/taglib/mpeg/id3v2/frames
    ${taglib_SOURCE_DIR}/taglib/mp4
)
target_compile_definitions(CassetteCat PRIVATE TAGLIB_STATIC CASSETTECAT_VERSION="${PROJECT_VERSION}")
# Debug builds run as "CassetteCat Dev", beside the installed app and with their own settings and data.
target_compile_definitions(CassetteCat PRIVATE $<$<CONFIG:Debug>:CASSETTECAT_DEV_BUILD>)
# Last.fm needs the project's own API account, so builds without LASTFM_API_KEY and LASTFM_API_SECRET leave it out.
if(NOT "$ENV{LASTFM_API_KEY}" STREQUAL "" AND NOT "$ENV{LASTFM_API_SECRET}" STREQUAL "")
    target_compile_definitions(CassetteCat PRIVATE CASSETTECAT_LASTFM_API_KEY="$ENV{LASTFM_API_KEY}"
                                                   CASSETTECAT_LASTFM_API_SECRET="$ENV{LASTFM_API_SECRET}")
endif()

set_target_properties(CassetteCat PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
)
# Hardening the toolchains leave off by default: Control Flow Guard on Windows and immediate binding with a
# read-only relocation table on Linux. PIE, stack protection and fortified calls are already on by default there.
if(MSVC)
    target_compile_options(CassetteCat PRIVATE /guard:cf)
    target_link_options(CassetteCat PRIVATE /guard:cf)
    # Merged into the manifest the linker makes. MinGW makes none, so there app.rc adds it.
    target_sources(CassetteCat PRIVATE src/app.manifest)
elseif(UNIX AND NOT APPLE)
    target_link_options(CassetteCat PRIVATE -Wl,-z,relro,-z,now)
endif()
if(UNIX AND NOT APPLE)
    set_target_properties(CassetteCat PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
endif()

include(GNUInstallDirs)

install(TARGETS CassetteCat
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    COMPONENT runtime
)

if(UNIX AND NOT APPLE)
    # Qt's deploy script takes only the default platform plugin, xcb, so Wayland sessions would fall back to XWayland.
    file(GLOB waylandPlugins "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/platforms/libqwayland*.so")
    list(TRANSFORM waylandPlugins REPLACE ".*/lib" "")
    set(waylandOptions
        INCLUDE_PLUGINS ${waylandPlugins}
        INCLUDE_PLUGIN_TYPES
            wayland-decoration-client
            wayland-graphics-integration-client
            wayland-shell-integration
    )
endif()

qt_generate_deploy_qml_app_script(
    TARGET CassetteCat
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
    ${waylandOptions}
)

install(SCRIPT ${deploy_script} COMPONENT runtime)

if(NOT APPLE)
    install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION ${CMAKE_INSTALL_DOCDIR} COMPONENT runtime)
endif()

# OpenSSL comes as a DLL on Windows, so it ships next to the app.
if(WIN32)
    get_filename_component(opensslRoot "${OPENSSL_INCLUDE_DIR}" DIRECTORY)
    file(GLOB opensslCryptoDll "${opensslRoot}/bin/libcrypto-3*.dll")
    if(NOT opensslCryptoDll)
        message(FATAL_ERROR "No libcrypto DLL in ${opensslRoot}/bin")
    endif()
    add_custom_command(TARGET CassetteCat POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${opensslCryptoDll} "$<TARGET_FILE_DIR:CassetteCat>"
    )
    install(FILES ${opensslCryptoDll} DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT runtime)
endif()

if(UNIX AND NOT APPLE)
    install(FILES
        packaging/linux/io.github.samyyy2311.CassetteCat.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
        COMPONENT runtime
    )
    install(FILES
        packaging/linux/io.github.samyyy2311.CassetteCat.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
        COMPONENT runtime
    )
    install(FILES
        assets/cassettecat_icon.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
        RENAME io.github.samyyy2311.CassetteCat.png
        COMPONENT runtime
    )
    # The .deb and .rpm keep the app in /opt, so these put it in the menu and on the PATH. A plain install skips them.
    install(FILES packaging/linux/io.github.samyyy2311.CassetteCat.desktop
        DESTINATION /usr/share/applications COMPONENT linux-desktop EXCLUDE_FROM_ALL)
    install(FILES packaging/linux/io.github.samyyy2311.CassetteCat.metainfo.xml
        DESTINATION /usr/share/metainfo COMPONENT linux-desktop EXCLUDE_FROM_ALL)
    install(FILES assets/cassettecat_icon.png
        DESTINATION /usr/share/icons/hicolor/256x256/apps
        RENAME io.github.samyyy2311.CassetteCat.png
        COMPONENT linux-desktop EXCLUDE_FROM_ALL)
    install(CODE [[
        file(MAKE_DIRECTORY "$ENV{DESTDIR}/usr/bin")
        file(CREATE_LINK /opt/cassettecat/bin/CassetteCat "$ENV{DESTDIR}/usr/bin/CassetteCat" SYMBOLIC)
    ]] COMPONENT linux-desktop EXCLUDE_FROM_ALL)
endif()

if(UNIX AND NOT APPLE)
    include(cmake/Packaging.cmake)
endif()

if(APPLE)
    # macdeployqt leaves out the plugin that draws the SVG icons unless the app links Qt Svg.
    find_package(Qt6 REQUIRED COMPONENTS Svg)
    target_link_libraries(CassetteCat PRIVATE "-framework Security" "-framework CoreFoundation" "-framework AppKit"
        "-framework MediaPlayer" Qt6::Svg)
    set(macIcon "${CMAKE_CURRENT_SOURCE_DIR}/assets/cassettecat.icns")
    set_source_files_properties("${macIcon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(CassetteCat PRIVATE "${macIcon}")
    # macOS only accepts numbers here, so a CI version such as 0.0.0-ci loses its suffix.
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" macBundleVersion "${CASSETTECAT_PACKAGE_VERSION}")
    set_target_properties(CassetteCat PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.samyyy2311.CassetteCat
        MACOSX_BUNDLE_BUNDLE_NAME CassetteCat
        MACOSX_BUNDLE_ICON_FILE cassettecat.icns
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${macBundleVersion}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${macBundleVersion}"
    )
endif()

if(WIN32)
    add_custom_target(deploy
        COMMAND "$<TARGET_FILE_DIR:Qt6::Core>/windeployqt.exe" --release --no-translations --skip-plugin-types qmltooling --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml" "$<TARGET_FILE:CassetteCat>"
        DEPENDS CassetteCat
        COMMENT "Deploying Qt runtime libraries with windeployqt"
    )
endif()

if(CASSETTECAT_BUILD_TESTING AND BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS QmlTools)
    add_test(NAME self-check COMMAND CassetteCat --self-check)
    add_test(NAME catalog-tracklist COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_catalogtracklist.qml" -import "${CMAKE_CURRENT_SOURCE_DIR}/qml")
    add_test(NAME menus COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_menus.qml" -import "${CMAKE_CURRENT_SOURCE_DIR}/qml")
    # The style main.cpp sets.
    set_tests_properties(menus PROPERTIES ENVIRONMENT QT_QUICK_CONTROLS_STYLE=Basic)
    add_test(NAME track-titles COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_tracktitles.qml")
    add_test(NAME queue-order COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_queueorder.qml")
    add_test(NAME imported-playlists COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_importedplaylists.qml")
    add_test(NAME milestones COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_milestones.qml")
    add_test(NAME record-periods COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_recordperiods.qml")
    add_test(NAME record-cards COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_recordcards.qml")
    add_test(NAME library-tidy COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_librarytidy.qml")
    add_test(NAME likes-sync COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_likessync.qml")
    add_test(NAME backup COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_backup.qml")
    add_test(NAME lyrics-text COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_lyricstext.qml")
    add_test(NAME queue-model COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_queuemodel.qml" -import "${CMAKE_CURRENT_SOURCE_DIR}/qml")
    add_test(NAME translatable-text COMMAND "${CMAKE_COMMAND}" -DQML_DIR=${CMAKE_CURRENT_SOURCE_DIR}/qml -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_translatable.cmake")
    add_test(NAME press-area COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_pressarea.qml" -import "${CMAKE_CURRENT_SOURCE_DIR}/qml")
    add_test(NAME bottom-sheet COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_bottomsheet.qml" -import "${CMAKE_CURRENT_SOURCE_DIR}/qml")
    add_test(NAME setting-choice-group COMMAND Qt6::qmltestrunner -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_settingchoicegroup.qml" -import "${CMAKE_CURRENT_SOURCE_DIR}/qml")
    get_property(allTests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${allTests} PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endif()
