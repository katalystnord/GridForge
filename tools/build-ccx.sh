#!/bin/sh
# build-ccx.sh -- build and install the ccx that GridForge ships (CalculiX
# 2.23), from its released source, into build-ccx/install/bin/ccx.
#
# David, 2026-11-18: the AppImage bundles ccx, so every user solves with the
# version the tests and examples were solved with. ccx (GPL-2.0-only) stays
# a separate program the CalculiX toolkit's adapter runs; its source goes on
# the release page beside the AppImage (tools/appimage/README.md).
#
# Sources, pinned by SHA-256 as fetched from the official sites on
# 2026-11-18 (neither site publishes checksums):
#   ccx 2.23     http://www.dhondt.de/ccx_2.23.src.tar.bz2
#   SPOOLES 2.2  https://www.netlib.org/linalg/spooles/spooles.2.2.tgz
#                (public domain; ccx's sparse solver, built here as ccx's
#                makefile expects it, beside the CalculiX folder)
# ARPACK, LAPACK and BLAS are the system's (Ubuntu: libarpack2-dev,
# liblapack-dev, libblas-dev, gfortran); on Windows MSYS2's, on macOS
# conda-forge's (tools/ccx-make.sh).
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

# Each from its upstream, else from Debian's archive, whose copies are the
# same bytes (checked 2026-12-11: GitHub's runner could not reach netlib
# that day). Either way the file must match its pin.
ccx_url=http://www.dhondt.de/ccx_2.23.src.tar.bz2
ccx_also=https://deb.debian.org/debian/pool/main/c/calculix-ccx/calculix-ccx_2.23.orig.tar.bz2
ccx_sha=9c88385c10fb04f5dc6c4e98027a51bebdd8aee3920e05190d6c1dd08357d6e7
spooles_url=https://www.netlib.org/linalg/spooles/spooles.2.2.tgz
spooles_also=https://deb.debian.org/debian/pool/main/s/spooles/spooles_2.2.orig.tar.gz
spooles_sha=a84559a0e987a1e423055ef4fdf3035d55b65bbe4bf915efaa1a35bef7f8c5dd
want="ccx 2.23 $ccx_sha, SPOOLES 2.2 $spooles_sha"

if [ "${1:-}" != "-f" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
    exit 0
fi

sha256() {  # checks "sha  file" lines; macOS has shasum, not sha256sum
    if command -v sha256sum >/dev/null; then sha256sum -c --quiet -; else shasum -a 256 -c --quiet -; fi
}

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
    echo "$3  $downloads/$4" | sha256 || {
        echo "build-ccx.sh: $4 is not the file pinned here" >&2
        exit 1
    }
}
fetch "$ccx_url" "$ccx_also" "$ccx_sha" ccx_2.23.src.tar.bz2
fetch "$spooles_url" "$spooles_also" "$spooles_sha" spooles.2.2.tgz

echo "=== Building ccx 2.23 for GridForge ==="
rm -rf "$obj"
mkdir -p "$obj/SPOOLES.2.2"
tar xjf "$downloads/ccx_2.23.src.tar.bz2" -C "$obj"
tar xzf "$downloads/spooles.2.2.tgz" -C "$obj/SPOOLES.2.2"

"$here/tools/ccx-make.sh" "$obj/SPOOLES.2.2" "$obj/CalculiX/ccx_2.23/src" "$prefix/bin/ccx"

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

# macOS: the libraries ccx loads from the conda-forge environment
# (gfortran's runtime, ARPACK, BLAS, LAPACK), copied into lib beside bin,
# followed from each to the next; then made to load only those and signed
# ad hoc by the same fixer as GridForge.app (tools/macos/fix-bundle.py).
# The installer puts them in the app's Frameworks (CMakeLists.txt).
if [ "$(uname -s)" = Darwin ]; then
    rm -rf "$prefix/lib"
    mkdir -p "$prefix/lib"
    todo="$prefix/bin/ccx"
    while [ -n "$todo" ]; do
        next=
        for f in $todo; do
            for dep in $(otool -L "$f" | tail -n +2 | awk '{ print $1 }'); do
                case $dep in /usr/lib/*|/System/*) continue ;; esac
                name=$(basename "$dep")
                [ -e "$prefix/lib/$name" ] && continue
                [ -e "$CONDA_PREFIX/lib/$name" ] || {
                    echo "build-ccx.sh: $f loads $dep, not found in $CONDA_PREFIX/lib" >&2
                    exit 1
                }
                cp -L "$CONDA_PREFIX/lib/$name" "$prefix/lib/$name"
                chmod u+w "$prefix/lib/$name"
                next="$next $prefix/lib/$name"
            done
        done
        todo=$next
    done
    ls "$prefix/lib"
    python3 "$here/tools/macos/fix-bundle.py" "$prefix" "$prefix/lib"
fi

mkdir -p "$prefix/share/doc/ccx"
for f in "$obj"/CalculiX/ccx_2.23/src/gpl-2.0.txt "$obj"/CalculiX/ccx_2.23/src/LOGBOOK "$obj"/CalculiX/ccx_2.23/src/README.INSTALL; do
    [ -f "$f" ] && cp "$f" "$prefix/share/doc/ccx/"
done
[ -f "$prefix/share/doc/ccx/gpl-2.0.txt" ] || {
    echo "build-ccx.sh: ccx's licence (gpl-2.0.txt) was not found to ship with it" >&2
    exit 1
}
"$prefix/bin/ccx" -v 2>&1 | grep -q "Version 2.23" || {
    echo "build-ccx.sh: the ccx built does not say Version 2.23" >&2
    exit 1
}
printf '%s\n' "$want" >"$stamp"
echo "ccx 2.23 in $prefix/bin/ccx"
