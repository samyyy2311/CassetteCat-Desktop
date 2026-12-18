#!/usr/bin/env bash
# Installs CassetteCat from the apt and Flatpak repositories served at <address>, on a clean Debian.
set -euo pipefail
base=$1
app=io.github.samyyy2311.CassetteCat
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq ca-certificates curl flatpak > /dev/null

curl -fsSL "$base/site/cassettecat-archive-keyring.gpg" -o /usr/share/keyrings/cassettecat-archive-keyring.gpg
echo "deb [signed-by=/usr/share/keyrings/cassettecat-archive-keyring.gpg] $base/apt ./" > /etc/apt/sources.list.d/cassettecat.list
apt-get update -qq
apt-get install -y -qq cassettecat > /dev/null
dpkg -s cassettecat | grep '^Version:'
if ldd /opt/cassettecat/bin/CassetteCat | grep 'not found'; then
    echo "The installed app misses a library"
    exit 1
fi

flatpak remote-add --user --gpg-import=/usr/share/keyrings/cassettecat-archive-keyring.gpg cassettecat "$base/site/flatpak/"
flatpak remote-ls --user cassettecat | grep "$app"
flatpak install --user -y --noninteractive --no-deps cassettecat "$app//stable"
flatpak info --user "$app//stable" | grep -i 'version'
