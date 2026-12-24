#!/usr/bin/env bash
# Fails if a .deb or .rpm puts anything outside /opt/cassettecat, other than the launcher link, menu entry, metainfo
# and icon, or if its install scripts run ldconfig. The bundled Qt must never reach /usr, where its libraries, plugins
# and qt.conf would be picked up by the system's own Qt programs, as happened with 1.2.0. Also fails if an .rpm offers
# its bundled libraries to the system or asks the system for them.
# Usage: check-packages.sh <package.deb|package.rpm>...
set -euo pipefail
app='io\.github\.samyyy2311\.CassetteCat'
allowed="^(opt/cassettecat/.+|usr/bin/CassetteCat|usr/share/applications/$app\.desktop|usr/share/metainfo/$app\.metainfo\.xml|usr/share/icons/hicolor/256x256/apps/$app\.png|usr/lib/\.build-id/.+)$"
docs=opt/cassettecat/share/doc/CassetteCat
required=(opt/cassettecat/bin/CassetteCat usr/bin/CassetteCat "$docs/LICENSE" "$docs/THIRD_PARTY_NOTICES.md")

(( $# > 0 )) || { echo "Usage: $0 <package.deb|package.rpm>..." >&2; exit 2; }
status=0
for package in "$@"; do
    case $package in
        # Files and links only, without the leading "./" or "/"; folders are left out, as the system owns /usr's.
        *.deb)
            # The plain listing marks folders with a trailing "/" and keeps names whole, links and spaces included.
            files=$(dpkg-deb --fsys-tarfile "$package" | tar -tf - | sed '\|/$|d; s|^\./||')
            control=$(mktemp -d)
            if ! dpkg-deb -e "$package" "$control"; then
                rm -rf "$control"
                echo "::error::$package's install scripts could not be read"
                status=1
                continue
            fi
            scripts=$(cat "$control"/preinst "$control"/postinst "$control"/prerm "$control"/postrm 2> /dev/null || true)
            rm -rf "$control" ;;
        *.rpm)
            files=$(rpm -qp --qf '[%{FILEMODES:perms} %{FILENAMES}\n]' "$package" | sed '/^d/d; s|^[^ ]* /||')
            scripts=$(rpm -qp --scripts "$package") ;;
        *) echo "::error::$package is neither a .deb nor an .rpm"; status=1; continue ;;
    esac
    name=$(basename "$package")
    bad=0
    if [[ $package == *.rpm ]]; then
        offered=$(rpm -qp --provides "$package" | grep -F .so || true)
        asked=$(rpm -qp --requires "$package" | sed 's/(.*//' | sort -u |
            grep -xFf <(sed -n 's|.*/||; /\.so/p' <<< "$files") || true)
        if [[ -n $offered$asked ]]; then
            echo "::error::$name must not offer its bundled libraries to the system or ask for them (first 50 shown):"
            printf '%s\n' "$offered" "$asked" | sed '/^$/d' | head -n 50
            bad=1
        fi
    fi
    outside=$(grep -vE "$allowed" <<< "$files" || true)
    if [[ -n $outside ]]; then
        echo "::error::$name installs $(wc -l <<< "$outside") files outside /opt/cassettecat (first 50 shown):"
        head -n 50 <<< "$outside"
        bad=1
    fi
    for path in "${required[@]}"; do
        grep -qxF "$path" <<< "$files" || { echo "::error::$name has no $path"; bad=1; }
    done
    if grep -qw ldconfig <<< "$scripts"; then
        echo "::error::$name runs ldconfig when installed, which only happens when it puts libraries in a system folder"
        bad=1
    fi
    if (( bad )); then status=1; continue; fi
    echo "$name: $(wc -l <<< "$files") files, all in /opt/cassettecat or the allowed system paths"
done
exit "$status"
