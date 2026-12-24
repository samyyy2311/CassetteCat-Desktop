set(CPACK_PACKAGE_NAME "CassetteCat")
set(CPACK_PACKAGE_VENDOR "CassetteCat contributors")
set(CPACK_PACKAGE_CONTACT "https://github.com/samyyy2311/CassetteCat-Desktop/issues")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A local-first desktop music player")
set(CPACK_PACKAGE_VERSION "${CASSETTECAT_PACKAGE_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "CassetteCat-${CASSETTECAT_PACKAGE_VERSION}-${CMAKE_SYSTEM_NAME}")

set(CPACK_GENERATOR "DEB;RPM")
# Qt comes with the app, so it stays out of /usr, where its libraries and qt.conf would reach other Qt programs.
set(CPACK_SET_DESTDIR ON)
set(CPACK_INSTALL_PREFIX /opt/cassettecat)
set(CPACK_INSTALL_CMAKE_PROJECTS
    "${CMAKE_BINARY_DIR};${PROJECT_NAME};runtime;/;${CMAKE_BINARY_DIR};${PROJECT_NAME};linux-desktop;/")
set(CPACK_DEBIAN_PACKAGE_NAME "cassettecat")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "CassetteCat contributors")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/samyyy2311/CassetteCat-Desktop")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_RPM_PACKAGE_NAME "cassettecat")
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
# Folders the system's own packages hold.
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /opt /usr/share/applications /usr/share/metainfo /usr/share/icons /usr/share/icons/hicolor
    /usr/share/icons/hicolor/256x256 /usr/share/icons/hicolor/256x256/apps)

# The bundled libraries are for this app only: offered to the system, they could stand in for its own Qt or FFmpeg.
# What isn't offered can't be asked for either, or the package wouldn't install.
set(CPACK_RPM_SPEC_MORE_DEFINE "%global __provides_exclude_from ^/opt/cassettecat/
%global __requires_exclude ^lib(Qt6|avcodec|avformat|avutil|swresample|swscale|icu)")

set(CPACK_DEBIAN_PACKAGE_VERSION "${CASSETTECAT_PACKAGE_VERSION}")
set(CPACK_RPM_PACKAGE_VERSION "${CASSETTECAT_PACKAGE_VERSION}")
if(CASSETTECAT_PACKAGE_VERSION MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)-(.+)$")
    set(CPACK_DEBIAN_PACKAGE_VERSION "${CMAKE_MATCH_1}~${CMAKE_MATCH_2}")
    set(CPACK_RPM_PACKAGE_VERSION "${CMAKE_MATCH_1}")
    set(CPACK_RPM_PACKAGE_RELEASE "0.${CMAKE_MATCH_2}")
endif()

include(CPack)
