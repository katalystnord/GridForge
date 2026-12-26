#!/bin/sh
# build-opencfs.sh -- build and install the openCFS that GridForge's openCFS
# toolkit runs, from its source, into build-opencfs/install (bin/cfs and
# share/xml, the schemas it reads its input by).
#
# David, 2026-12-26: openCFS for electric fields, magnetic fields and sound.
# It is MIT, and stays a separate program the toolkit's adapter runs. Built
# here without Intel's libraries (its ready-made builds carry them) and
# without SuiteSparse (GPL), the one part of its usual build that makes its
# binaries "not meant for distribution": SuperLU (BSD) solves instead, and
# gave the same numbers (docs/survey/em-acoustics-solvers.md). The script
# refuses a build that does not call itself distributable.
#
# Pinned: openCFS's commit, from https://gitlab.com/openCFS/cfs. What it is
# made with (Boost, HDF5, Xerces, OpenBLAS, ARPACK, METIS, SuperLU, ...) it
# fetches itself, at the versions that commit names.
#
# Needs git, cmake, make, g++, gfortran, m4, perl, patch, curl. About ten
# minutes the first time.
#
# Usage: tools/build-opencfs.sh [-f]   (-f: build even if the stamp matches)
# GF_OPENCFS_JOBS: how many at once (default 8).

set -eu

commit=440fc4980c973bf8d1916f2f0e99b9fe21ff802a
url=https://gitlab.com/openCFS/cfs.git

here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$here/build-opencfs"
src="$build/src"
obj="$build/obj"
prefix="$build/install"
stamp="$prefix/.gridforge-opencfs"
want="openCFS $commit, OpenBLAS, SuperLU, ARPACK, METIS; no SuiteSparse, no MKL"
jobs=${GF_OPENCFS_JOBS:-8}

if [ "${1:-}" != "-f" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
    exit 0
fi
for tool in git cmake make g++ gfortran m4 perl patch curl; do
    command -v "$tool" >/dev/null || { echo "build-opencfs.sh: $tool is needed" >&2; exit 1; }
done

mkdir -p "$src"
if [ "$(git -C "$src" rev-parse --show-toplevel 2>/dev/null)" != "$src" ]; then
    git -C "$src" init -q
fi
if [ "$(git -C "$src" rev-parse -q --verify HEAD 2>/dev/null)" != "$commit" ]; then
    git -C "$src" fetch -q --depth 1 "$url" "$commit"
    git -C "$src" checkout -q --detach "$commit"
fi

echo "=== Building openCFS for GridForge ==="
rm -rf "$obj"
mkdir -p "$obj"
off=""
for part in PARDISO FEAST IPOPT DUMAS GINKGO AMGCL LIS CGNS GIDPOST ENSIGHT EMBEDDED_PYTHON SUITESPARSE; do
    off="$off -DUSE_$part=OFF"
done
# shellcheck disable=SC2086
cmake -S "$src" -B "$obj" -DCMAKE_BUILD_TYPE=Release -DUSE_BLAS_LAPACK=OPENBLAS $off \
    -DUSE_SUPERLU=ON -DUSE_ARPACK=ON -DUSE_METIS=ON \
    -DCFS_DEPS_PRECOMPILED=OFF -DCFS_DEPS_BUILD_THREADS="$jobs" \
    -DBUILD_CFSTOOL=OFF -DBUILD_CFSDAT=OFF -DBUILD_UNIT_TESTS=OFF -DCFS_TESTSUITE=OFF >"$build/cmake.log" 2>&1 || {
    tail -30 "$build/cmake.log" >&2
    exit 1
}
make -C "$obj" -j"$jobs" >"$build/make.log" 2>&1 || {
    grep -nE "error:|Error [0-9]|fatal" "$build/make.log" | head -20 >&2
    tail -20 "$build/make.log" >&2
    exit 1
}

rm -rf "$prefix"
mkdir -p "$prefix/bin" "$prefix/share/doc/opencfs"
strip -o "$prefix/bin/cfs" "$obj/bin/cfs"
cp -R "$src/share/xml" "$prefix/share/"
cp "$src/LICENSE" "$prefix/share/doc/opencfs/"
cp -R "$obj/license" "$prefix/share/doc/opencfs/parts"

CFS_SCHEMA_ROOT="$prefix/share/xml" "$prefix/bin/cfs" --version >"$build/version.txt" 2>&1 || true
grep -q "external licenses:.*distributable=YES.*gpl=NO" "$build/version.txt" || {
    echo "build-opencfs.sh: this build may not be passed on:" >&2
    grep "external licenses" "$build/version.txt" >&2
    exit 1
}
printf '%s\n' "$want" >"$stamp"
echo "openCFS in $prefix/bin/cfs"
