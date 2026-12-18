#!/bin/sh
# Installs CassetteCat from its signed apt repository, or with Flatpak where apt can't be used.
#   curl -fsSL https://samyyy2311.github.io/CassetteCat-Desktop/install.sh | sh
set -eu

site=${CASSETTECAT_SITE:-https://samyyy2311.github.io/CassetteCat-Desktop}
apt_repo=${CASSETTECAT_APT:-https://github.com/samyyy2311/CassetteCat-Desktop/releases/latest/download}
keyring=/usr/share/keyrings/cassettecat-archive-keyring.gpg

as_root() {
    if [ "$(id -u)" -eq 0 ]; then "$@"; else sudo "$@"; fi
}

install_apt() {
    echo "Adding the CassetteCat apt repository..."
    curl -fsSL "$site/cassettecat-archive-keyring.gpg" | as_root tee "$keyring" > /dev/null
    echo "deb [signed-by=$keyring] $apt_repo ./" | as_root tee /etc/apt/sources.list.d/cassettecat.list > /dev/null
    as_root apt-get update
    as_root apt-get install -y cassettecat
    echo "CassetteCat is installed. Open it from your app menu; it updates with your system."
}

install_flatpak() {
    echo "Installing CassetteCat with Flatpak..."
    flatpak install --user -y "$site/cassettecat.flatpakref"
    echo "CassetteCat is installed. Open it from your app menu; it updates with your Flatpak apps."
}

# Wrapped in a function, so nothing runs if the download stops partway.
main() {
    if command -v apt-get > /dev/null && command -v dpkg > /dev/null; then
        case $(dpkg --print-architecture) in
            amd64 | arm64) install_apt; return ;;
        esac
    fi
    if command -v flatpak > /dev/null; then
        install_flatpak
        return
    fi
    echo "This system has neither apt nor Flatpak. Install Flatpak, then run this again, or see $site/" >&2
    exit 1
}

main
