#!/bin/sh
# build-febio.sh -- build the FEBio that GridForge's FEBio toolkit runs, from its
# source, into build-febio/install (bin/febio4, and its own libraries in lib).
#
# David, 2027-01-01: FEBio is a core toolkit, for biological materials, and is to run
# without Intel's library. FEBio (MIT) stays a separate program the toolkit's adapter
# runs. Built from our branch, github.com/katalystnord/FEBio, whose direct solver is
# MUMPS (CeCILL-C); MMG (LGPL) remeshes. Nothing of Intel's and nothing under the GPL:
# levmar, for fitting a material's values to a curve, is left out.
#
# MUMPS is the system's (Ubuntu and Debian: libmumps-seq-dev), or the one in the
# folder GF_FEBIO_MUMPS, unpacked from that package and those it needs: usr/include,
# usr/lib/x86_64-linux-gnu.
#
# Needs git, cmake, make, g++. About three minutes.
#
# Usage: tools/build-febio.sh [-f]   (-f: build even if the stamp matches)
# GF_FEBIO_JOBS: how many at once (default 8).
# GF_FEBIO_AS_IS=1: build-febio/src and build-febio/mmg are there already
# (the .deb's source package carries them), and nothing is fetched.

set -eu

commit=ed2f1cacaf18cb9fa62161f314d57c1f7450e822
url=https://github.com/katalystnord/FEBio.git
mmg_commit=4d8232c8aebfed877935d75d4d4a67e850962422  # 5.8.0
mmg_url=https://github.com/MmgTools/mmg.git

here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$here/build-febio"
prefix="$build/install"
stamp="$prefix/.gridforge-febio"
mumps=${GF_FEBIO_MUMPS:-}
want="FEBio $commit, MMG $mmg_commit, MUMPS from ${mumps:-the system}"
jobs=${GF_FEBIO_JOBS:-8}

if [ "${1:-}" != "-f" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
    exit 0
fi
for tool in git cmake make g++; do
    command -v "$tool" >/dev/null || { echo "build-febio.sh: $tool is needed" >&2; exit 1; }
done

fetch() {  # folder, address, commit
    mkdir -p "$1"
    [ "$(git -C "$1" rev-parse --show-toplevel 2>/dev/null)" = "$1" ] || git -C "$1" init -q
    [ "$(git -C "$1" rev-parse -q --verify HEAD 2>/dev/null)" = "$3" ] || {
        git -C "$1" fetch -q --depth 1 "$2" "$3"
        git -C "$1" checkout -q --detach "$3"
    }
}
if [ -z "${GF_FEBIO_AS_IS:-}" ]; then
    fetch "$build/src" "$url" "$commit"
    fetch "$build/mmg" "$mmg_url" "$mmg_commit"
fi

echo "=== Building FEBio for GridForge ==="
rm -rf "$build/obj" "$build/mmg-obj" "$build/parts" "$prefix"
mkdir -p "$build/obj" "$prefix/bin" "$prefix/lib" "$prefix/share/doc/febio"
quietly() {  # a log, and a command
    log=$1
    shift
    "$@" >"$log" 2>&1 || {
        grep -nE "error:|CMake Error|undefined" "$log" | head -20 >&2
        tail -20 "$log" >&2
        exit 1
    }
}
# Messages name no folder of this computer.
neutral="-ffile-prefix-map=$build=febio"
quietly "$build/mmg.log" cmake -S "$build/mmg" -B "$build/mmg-obj" -DCMAKE_BUILD_TYPE=Release -DBUILD=MMG \
    -DUSE_SCOTCH=OFF -DUSE_ELAS=OFF -DUSE_VTK=OFF -DLIBMMG_STATIC=ON -DLIBMMG3D_STATIC=ON -DLIBMMGS_STATIC=ON -DLIBMMG2D_STATIC=ON \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_C_FLAGS="$neutral" -DCMAKE_INSTALL_PREFIX="$build/parts" -DCMAKE_INSTALL_LIBDIR=lib
quietly "$build/mmg.log" cmake --build "$build/mmg-obj" -j "$jobs" --target install

if [ -n "$mumps" ]; then
    at="$mumps/usr/lib/x86_64-linux-gnu"
    set -- -DMUMPS_INC="$mumps/usr/include" -DMUMPS_LIB="$at/libdmumps_seq.so"
    other=":$at:$at/openblas-pthread"
else
    [ -f /usr/include/dmumps_c.h ] || [ -f /usr/include/mumps_seq/dmumps_c.h ] || {
        echo "build-febio.sh: MUMPS is needed: sudo apt install libmumps-seq-dev, or GF_FEBIO_MUMPS" >&2
        exit 1
    }
    set --
    other=""
fi
# An unpacked MUMPS finds its own parts through febio4's path only if that is the older, inherited kind.
link="${other:+-Wl,--disable-new-dtags,-rpath-link,${other#:}}"
# Its libraries are in ../lib here, and in lib beside it where GridForge is installed.
quietly "$build/cmake.log" cmake -S "$build/src" -B "$build/obj" -DCMAKE_BUILD_TYPE=Release \
    -DUSE_MKL=OFF -DUSE_MUMPS=ON -DUSE_LEVMAR=OFF -DUSE_HYPRE=OFF -DUSE_FFTW=OFF -DUSE_SUPERLU_MT=OFF -DUSE_PDL=OFF \
    -DUSE_MMG=ON -DMMG_INC="$build/parts/include" -DMMG_LIB="$build/parts/lib/libmmg3d.a" -DMMGS_LIB="$build/parts/lib/libmmgs.a" \
    -DCMAKE_CXX_FLAGS="$neutral" -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH="\$ORIGIN:\$ORIGIN/lib:\$ORIGIN/../lib$other" \
    -DCMAKE_SHARED_LINKER_FLAGS="$link" -DCMAKE_EXE_LINKER_FLAGS="$link" "$@"
grep -q '^USE_MUMPS:BOOL=ON' "$build/obj/CMakeCache.txt"
quietly "$build/make.log" cmake --build "$build/obj" -j "$jobs" --target febio4

strip -o "$prefix/bin/febio4" "$build/obj/bin/febio4"
for library in "$build"/obj/lib/*.so; do
    strip --strip-unneeded -o "$prefix/lib/$(basename "$library")" "$library"
done
cp "$build/src/LICENSE" "$prefix/share/doc/febio/"
cp "$build/mmg/LICENSE" "$prefix/share/doc/febio/MMG-LICENSE"
"$prefix/bin/febio4" -info </dev/null >"$build/version.txt" 2>&1 || true
grep -q "FEBio version" "$build/version.txt" || {
    echo "build-febio.sh: the FEBio built does not start:" >&2
    head -5 "$build/version.txt" >&2
    exit 1
}
# Nothing of this computer in it, unless its MUMPS lies here.
if [ -z "$mumps" ] && strings "$prefix/bin/febio4" "$prefix"/lib/*.so | grep -nF -e "$here" -e "${HOME:-/nonexistent}/" >"$build/names.txt"; then
    echo "build-febio.sh: this build names the computer it was made on:" >&2
    head -5 "$build/names.txt" >&2
    exit 1
fi
if ldd "$prefix/bin/febio4" | grep -iE 'mkl|iomp|levmar|not found' >&2; then
    echo "build-febio.sh: this build needs what it may not" >&2
    exit 1
fi
printf '%s\n' "$want" >"$stamp"
echo "FEBio in $prefix/bin/febio4"
