#!/usr/bin/env bash
# Builds the signed apt index and Flatpak repository from a release's packages.
# Usage: build-repos.sh <folder with the .deb and .flatpak files> <output folder> <key fingerprint> <site address>
set -euo pipefail
assets=$1 out=$2 key=$3 site=$4
app=io.github.samyyy2311.CassetteCat
mkdir -p "$out/apt" "$out/site"

# A flat repository: the index goes on each release beside its .deb files, so apt reads it from releases/latest.
# A package whose label doesn't match its file name is left out, so apt never offers the wrong build.
for deb in "$assets"/*.deb; do
    arch=$(dpkg-deb -f "$deb" Architecture)
    if [[ $deb == *"-linux-$arch.deb" ]]; then
        cp "$deb" "$out/apt/"
    else
        echo "Leaving out $(basename "$deb"): it is labelled $arch"
    fi
done
(
    cd "$out/apt"
    apt-ftparchive packages . > Packages
    gzip -9kn Packages
    apt-ftparchive -o APT::FTPArchive::Release::Origin=CassetteCat -o APT::FTPArchive::Release::Label=CassetteCat \
        -o APT::FTPArchive::Release::Suite=stable release . > Release
    gpg --batch --yes --local-user "$key" --clearsign -o InRelease Release
    gpg --batch --yes --local-user "$key" --armor --detach-sign -o Release.gpg Release
)

# Bundles carry the version as their branch; the repository keeps every version on "stable" so installs update.
ostree init --mode=archive --repo="$out/import"
for bundle in "$assets"/*.flatpak; do
    flatpak build-import-bundle "$out/import" "$bundle"
done
ostree init --mode=archive --repo="$out/site/flatpak"
for ref in $(ostree refs --repo="$out/import" | grep "^app/$app/"); do
    arch=$(cut -d/ -f3 <<< "$ref")
    flatpak build-commit-from --src-repo="$out/import" --src-ref="$ref" --gpg-sign="$key" "$out/site/flatpak" "app/$app/$arch/stable"
done
flatpak build-update-repo --gpg-sign="$key" --title=CassetteCat --default-branch=stable "$out/site/flatpak"
rm -rf "$out/import"

gpg --export "$key" > "$out/site/cassettecat-archive-keyring.gpg"
public=$(gpg --export "$key" | base64 -w0)
cat > "$out/site/cassettecat.flatpakrepo" <<REPO
[Flatpak Repo]
Title=CassetteCat
Url=$site/flatpak/
Homepage=https://github.com/samyyy2311/CassetteCat-Desktop
Comment=A local-first desktop music player
GPGKey=$public
REPO
cat > "$out/site/cassettecat.flatpakref" <<REF
[Flatpak Ref]
Name=$app
Branch=stable
Title=CassetteCat
Url=$site/flatpak/
SuggestRemoteName=cassettecat
RuntimeRepo=https://dl.flathub.org/repo/flathub.flatpakrepo
IsRuntime=false
GPGKey=$public
REF
cp "$(dirname "$0")"/site/{index.html,install.sh} "$out/site/"
cp "$(dirname "$0")/../../assets/cassettecat_icon.png" "$out/site/icon.png"
mkdir -p "$out/site/screenshots"
cp "$(dirname "$0")"/../../assets/screenshots/home{,-light}.png "$out/site/screenshots/"
