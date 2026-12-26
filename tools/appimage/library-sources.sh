#!/bin/sh
# library-sources.sh -- the source of every copyleft library the AppImage
# carries from Ubuntu, for the release page beside it.
#
# Usage: tools/appimage/library-sources.sh APPDIR OUTPUT.tar
#
# linuxdeploy puts each carried library's own copyright file in
# usr/share/doc/<package>. Those that name a GPL or LGPL ask for the source
# beside the program, or offered with it (GPL-2.0 section 3, LGPL-2.1
# section 6): the source packages of exactly the versions carried, from
# Ubuntu, unchanged. The names and versions are in SOURCES.txt inside.
#
# apt runs on lists of its own, in a temporary folder: the system's are not
# touched, and no root is needed.
set -eu

app=$(CDPATH= cd -- "$1" && pwd)
case $2 in /*) out=$2 ;; *) out=$PWD/$2 ;; esac
work=$(mktemp -d "${TMPDIR:-/var/tmp}/gf-sources.XXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

. /etc/os-release
mkdir -p "$work/lists/partial" "$work/cache/archives/partial" "$work/sources" "$work/parts"
for suite in "$VERSION_CODENAME" "$VERSION_CODENAME-updates" "$VERSION_CODENAME-security"; do
    echo "deb-src [signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] http://archive.ubuntu.com/ubuntu $suite main universe"
done > "$work/sources.list"
apt_own() {
    apt-get -o Dir::Etc::sourcelist="$work/sources.list" -o Dir::Etc::sourceparts="$work/parts" \
            -o Dir::State::lists="$work/lists" -o Dir::Cache="$work/cache" -o APT::Sandbox::User="$(id -un)" "$@"
}
apt_own -qq update

for doc in "$app"/usr/share/doc/*/; do
    package=$(basename "$doc")
    case $package in gridforge | ccx) continue ;; esac
    if grep -qE 'GPL|General Public License' "$doc/copyright"; then
        dpkg-query -W -f '${source:Package} ${source:Version}\n' "$package"
    fi
done | sort -u > "$work/sources/SOURCES.txt"
[ -s "$work/sources/SOURCES.txt" ] || { echo "library-sources: no library found in $app" >&2; exit 1; }

cd "$work/sources"
while read -r source version; do
    # A version since replaced is no longer in the archive; Launchpad keeps
    # every one. The .dsc names its files, with their SHA-256.
    apt_own -qq source --download-only "$source=$version" 2>/dev/null || {
        at="https://launchpad.net/ubuntu/+archive/primary/+sourcefiles/$source/$version"
        dsc="${source}_${version#*:}.dsc"
        curl -fsSL -o "$dsc" "$at/$dsc"
        sed -n '/^Checksums-Sha256:/,/^[^ ]/s/^ \([0-9a-f]\{64\}\) [0-9]* \(.*\)$/\1  \2/p' "$dsc" > "$work/sums"
        [ -s "$work/sums" ] || { echo "library-sources: $dsc names no files" >&2; exit 1; }
        while read -r _ file; do
            curl -fsSL -o "$file" "$at/$file"
        done < "$work/sums"
        sha256sum -c --quiet "$work/sums"
    }
done < SOURCES.txt
count=$(wc -l < SOURCES.txt)
[ "$(ls ./*.dsc | wc -l)" -eq "$count" ] || { echo "library-sources: not every source was fetched" >&2; exit 1; }
tar -cf "$out" -C "$work" sources
echo "library-sources: $count source packages in $out ($(du -h "$out" | cut -f1))"
