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
# GF_OPENCFS_AS_IS=1: build-opencfs/src and build-opencfs/fetched are there already
# (the .deb's source package carries them), and nothing is fetched.

set -eu

commit=440fc4980c973bf8d1916f2f0e99b9fe21ff802a
url=https://gitlab.com/openCFS/cfs.git

here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$here/build-opencfs"
src="$build/src"
obj="$build/obj"
prefix="$build/install"
stamp="$prefix/.gridforge-opencfs"
want="openCFS $commit, OpenBLAS for any processor, SuperLU, ARPACK, METIS; no SuiteSparse, no MKL; neutral paths"
jobs=${GF_OPENCFS_JOBS:-8}

if [ "${1:-}" != "-f" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
    exit 0
fi
for tool in git cmake make g++ gfortran m4 perl patch curl; do
    command -v "$tool" >/dev/null || { echo "build-opencfs.sh: $tool is needed" >&2; exit 1; }
done

mkdir -p "$src"
if [ -z "${GF_OPENCFS_AS_IS:-}" ]; then
if [ "$(git -C "$src" rev-parse --show-toplevel 2>/dev/null)" != "$src" ]; then
    git -C "$src" init -q
fi
if [ "$(git -C "$src" rev-parse -q --verify HEAD 2>/dev/null)" != "$commit" ]; then
    git -C "$src" fetch -q --depth 1 "$url" "$commit"
    git -C "$src" checkout -q --detach "$commit"
fi
git -C "$src" checkout -q -- cfsdeps/openblas/External_OpenBLAS.cmake include/def_xmlschema.hh.in
fi

echo "=== Building openCFS for GridForge ==="
rm -rf "$obj/bin" "$obj/CMakeCache.txt" "$obj/CMakeFiles" "$obj/source" "$obj/lib" "$obj/include"
# What it fetched is kept; its parts are built again.
if [ -d "$obj/cfsdeps/cache" ]; then
    rm -rf "$build/fetched" && mv "$obj/cfsdeps/cache" "$build/fetched"
fi
rm -rf "$obj"
mkdir -p "$obj/cfsdeps"
if [ -d "$build/fetched" ]; then
    mv "$build/fetched" "$obj/cfsdeps/cache"
fi

# It is passed on, in GridForge's packages, so it is made to run elsewhere and to say
# nothing of the computer it was made on.
# OpenBLAS is otherwise for the processor it is built on alone: here, code for each kind,
# chosen as it starts, and the rest of it for any x86-64.
blas="$src/cfsdeps/openblas/External_OpenBLAS.cmake"
sed -i 's/^  -DBUILD_TESTING:BOOL=OFF)/  -DDYNAMIC_ARCH:BOOL=ON -DTARGET:STRING=GENERIC -DBUILD_TESTING:BOOL=OFF)/' "$blas"
grep -q 'DYNAMIC_ARCH:BOOL=ON' "$blas" || { echo "build-opencfs.sh: OpenBLAS's options are not where they were" >&2; exit 1; }
# Where it looks for its schemas when nobody says; GridForge's adapter does.
sed -i 's|"@XMLSCHEMA@"|"share/xml"|' "$src/include/def_xmlschema.hh.in"
# The folder it was built in, which compilers write into messages.
mkdir -p "$obj/compilers"
for name in gcc g++ gfortran; do
    printf '#!/bin/sh\nexec "%s" -ffile-prefix-map="%s"=opencfs "$@"\n' "$(command -v $name)" "$build" >"$obj/compilers/$name"
    chmod +x "$obj/compilers/$name"
done
export CC="$obj/compilers/gcc" CXX="$obj/compilers/g++" FC="$obj/compilers/gfortran"
printf '#!/bin/sh\necho gridforge\n' >"$obj/compilers/host"
chmod +x "$obj/compilers/host"
off=""
for part in PARDISO FEAST IPOPT DUMAS GINKGO AMGCL LIS CGNS GIDPOST ENSIGHT EMBEDDED_PYTHON SUITESPARSE; do
    off="$off -DUSE_$part=OFF"
done
# shellcheck disable=SC2086
cmake -S "$src" -B "$obj" -DCMAKE_BUILD_TYPE=Release -DUSE_BLAS_LAPACK=OPENBLAS $off \
    -DUSE_SUPERLU=ON -DUSE_ARPACK=ON -DUSE_METIS=ON \
    -DCFS_DEPS_PRECOMPILED=OFF -DCFS_DEPS_BUILD_THREADS="$jobs" \
    -DHOSTNAME="$obj/compilers/host" \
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
# gfortran writes each source's path into what its reads and writes say when they fail, whatever
# -ffile-prefix-map says: a neutral one there, as long, so nothing in the program moves.
FROM="$build" perl -0777 -pi -e 'my $f = $ENV{FROM}; my $t = substr("opencfs" . "/" x length($f), 0, length($f)); s/\Q$f\E/$t/g' "$prefix/bin/cfs"
cp -R "$src/share/xml" "$prefix/share/"
cp "$src/LICENSE" "$prefix/share/doc/opencfs/"
cp -R "$obj/license" "$prefix/share/doc/opencfs/parts"

CFS_SCHEMA_ROOT="$prefix/share/xml" "$prefix/bin/cfs" --version >"$build/version.txt" 2>&1 || true
grep -q "external licenses:.*distributable=YES.*gpl=NO" "$build/version.txt" || {
    echo "build-opencfs.sh: this build may not be passed on:" >&2
    grep "external licenses" "$build/version.txt" >&2
    exit 1
}
# Nothing of this computer in it.
if strings -n 4 "$prefix/bin/cfs" | grep -nF -e "$here" -e "${HOME:-/nonexistent}/" -e "$(uname -n)" >"$build/names.txt"; then
    echo "build-opencfs.sh: this build names the computer it was made on:" >&2
    head -5 "$build/names.txt" >&2
    exit 1
fi
printf '%s\n' "$want" >"$stamp"
echo "openCFS in $prefix/bin/cfs"
