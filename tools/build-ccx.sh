#!/bin/sh
# build-ccx.sh -- build and install the ccx that GridForge ships (CalculiX
# 2.24), from its released source and GridForge's repairs to it
# (tools/ccx-patches), into build-ccx/install/bin/ccx.
#
# David, 2026-11-18: GridForge comes with its ccx, so every user solves with the
# version the tests and examples were solved with. ccx (GPL-2.0-only) stays
# a separate program the CalculiX toolkit's adapter runs; its source goes on
# the release page beside the packages (tools/deb/README.md).
#
# Sources, pinned by SHA-256 as fetched from the official sites on
# 2026-11-18, ccx 2.24 on 2026-12-25 (neither site publishes checksums):
#   ccx 2.24     http://www.dhondt.de/ccx_2.24.src.tar.bz2
#   SPOOLES 2.2  https://www.netlib.org/linalg/spooles/spooles.2.2.tgz
#                (public domain; ccx's sparse solver, built here as ccx's
#                makefile expects it, beside the CalculiX folder)
# ARPACK, LAPACK and BLAS are the system's (Ubuntu: libarpack2-dev,
# liblapack-dev, libblas-dev, gfortran).
#
# The build itself, and why its compiler settings: tools/ccx-make.sh (one
# recipe, shared with the .deb).
#
# Usage: tools/build-ccx.sh [-f]   (-f: build even if the stamp matches)

set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$here/build-ccx"
downloads="$build/downloads"
obj="$build/obj"
prefix="$build/install"
stamp="$prefix/.gridforge-ccx"

# Each from its upstream, else SPOOLES from Debian's archive (it has no ccx
# 2.24 yet) and ccx from its site's other door; Debian's copy is the same
# bytes (checked 2026-12-11: GitHub's runner could not reach netlib
# that day). Either way the file must match its pin.
ccx_url=http://www.dhondt.de/ccx_2.24.src.tar.bz2
ccx_also=https://www.dhondt.de/ccx_2.24.src.tar.bz2
ccx_sha=aacf7a861a3612f742171dfbe6e3dbecf4b1b59ddd1188f3a45fd51b25639005
spooles_url=https://www.netlib.org/linalg/spooles/spooles.2.2.tgz
spooles_also=https://deb.debian.org/debian/pool/main/s/spooles/spooles_2.2.orig.tar.gz
spooles_sha=a84559a0e987a1e423055ef4fdf3035d55b65bbe4bf915efaa1a35bef7f8c5dd
repairs=$(cat "$here"/tools/ccx-patches/*.patch "$here"/tools/ccx-patches/spooles/*.patch | sha256sum | cut -d" " -f1)
want="ccx 2.24 $ccx_sha, repairs $repairs, SPOOLES 2.2 $spooles_sha"

if [ "${1:-}" != "-f" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
    exit 0
fi

fetch() {  # url other-url sha file
    if [ ! -f "$downloads/$4" ]; then
        mkdir -p "$downloads"
        for url in "$1" "$2"; do
            if curl -sSfL --connect-timeout 20 --retry 2 -o "$downloads/$4.part" "$url"; then
                mv "$downloads/$4.part" "$downloads/$4"
                break
            fi
            echo "build-ccx.sh: could not fetch $url" >&2
        done
        [ -f "$downloads/$4" ] || { echo "build-ccx.sh: $4 could not be fetched" >&2; exit 1; }
    fi
    echo "$3  $downloads/$4" | sha256sum -c --quiet - || {
        echo "build-ccx.sh: $4 is not the file pinned here" >&2
        exit 1
    }
}
fetch "$ccx_url" "$ccx_also" "$ccx_sha" ccx_2.24.src.tar.bz2
fetch "$spooles_url" "$spooles_also" "$spooles_sha" spooles.2.2.tgz

echo "=== Building ccx 2.24 for GridForge ==="
rm -rf "$obj"
mkdir -p "$obj/SPOOLES.2.2"
tar xjf "$downloads/ccx_2.24.src.tar.bz2" -C "$obj"
tar xzf "$downloads/spooles.2.2.tgz" -C "$obj/SPOOLES.2.2"

"$here/tools/ccx-make.sh" "$obj/SPOOLES.2.2" "$obj/CalculiX/ccx_2.24/src" "$prefix/bin/ccx"

# Windows (MSYS2): the DLLs ccx.exe takes from MSYS2, beside it, where
# Windows looks first; the installer ships them so (CMakeLists.txt).
if [ -f "$prefix/bin/ccx.exe" ]; then
    rm -f "$prefix"/bin/*.dll
    ldd "$prefix/bin/ccx.exe" | awk '$3 ~ /^\/(ucrt64|mingw64|clang64)\// { print $3 }' | sort -u |
        while read -r dll; do cp "$dll" "$prefix/bin/"; done
    ls "$prefix"/bin/*.dll >/dev/null 2>&1 || {
        echo "build-ccx.sh: no MSYS2 DLLs found for ccx.exe" >&2
        exit 1
    }
fi

mkdir -p "$prefix/share/doc/ccx"
for f in "$obj"/CalculiX/ccx_2.24/src/gpl-2.0.txt "$obj"/CalculiX/ccx_2.24/src/LOGBOOK "$obj"/CalculiX/ccx_2.24/src/README.INSTALL; do
    [ -f "$f" ] && cp "$f" "$prefix/share/doc/ccx/"
done
[ -f "$prefix/share/doc/ccx/gpl-2.0.txt" ] || {
    echo "build-ccx.sh: ccx's licence (gpl-2.0.txt) was not found to ship with it" >&2
    exit 1
}
"$prefix/bin/ccx" -v 2>&1 | grep -q "Version 2.24" || {
    echo "build-ccx.sh: the ccx built does not say Version 2.24" >&2
    exit 1
}
mkdir -p "$prefix/share/doc/ccx/repairs"
cp -r "$here"/tools/ccx-patches/* "$prefix/share/doc/ccx/repairs/"
# Last: a build cut short is not taken for a whole one.
printf '%s\n' "$want" >"$stamp"
echo "ccx 2.24 in $prefix/bin/ccx"
