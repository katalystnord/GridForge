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
# MUMPS is built here too, with OpenMP and METIS's ordering, and linked in: Ubuntu's
# own build has no OpenMP and took up to twice as long on 8 threads; this one is level
# with Intel's (docs/febio.md, "How fast"). It needs an OpenBLAS that uses OpenMP
# as well: beside the one with threads of its own it is slower than Ubuntu's MUMPS.
# Both are the system's (Ubuntu and Debian: libmetis-dev, libopenblas0-openmp), or
# unpacked from those packages in the folder GF_FEBIO_ROOT (usr/include,
# usr/lib/x86_64-linux-gnu).
#
# Needs git, curl, cmake, make, g++, gfortran. About four minutes.
#
# Usage: tools/build-febio.sh [-f]   (-f: build even if the stamp matches)
# GF_FEBIO_JOBS: how many at once (default 8).
# GF_FEBIO_BUILD: where to build, in place of build-febio.
# GF_FEBIO_AS_IS=1: its src, mmg and mumps are there already
# (the .deb's source package carries them), and nothing is fetched.

set -eu

commit=d34e2ca35350eea4710bb2441af6c04e31fe2710
url=https://github.com/katalystnord/FEBio.git
mmg_commit=4d8232c8aebfed877935d75d4d4a67e850962422  # 5.8.0
mmg_url=https://github.com/MmgTools/mmg.git
mumps_version=5.8.2
mumps_sha=eb515aa688e6dbab414bb6e889ff4c8b23f1691a843c68da5230a33ac4db7039
mumps_url=https://mumps-solver.org/MUMPS_$mumps_version.tar.gz
mumps_also=https://deb.debian.org/debian/pool/main/m/mumps/mumps_$mumps_version.orig.tar.gz

here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build=${GF_FEBIO_BUILD:-$here/build-febio}
prefix="$build/install"
stamp="$prefix/.gridforge-febio"
root=${GF_FEBIO_ROOT:-}
want="FEBio $commit, MMG $mmg_commit, MUMPS $mumps_version with OpenMP, METIS and OpenBLAS from ${root:-the system}"
jobs=${GF_FEBIO_JOBS:-8}

if [ "${1:-}" != "-f" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$want" ]; then
    exit 0
fi
for tool in git curl cmake make g++ gfortran; do
    command -v "$tool" >/dev/null || { echo "build-febio.sh: $tool is needed" >&2; exit 1; }
done

# Before anything is cleared: an old build stays if the new one cannot be made.
at="$root/usr/lib/x86_64-linux-gnu"
blas="$at/openblas-openmp"
[ -f "$root/usr/include/metis.h" ] && [ -f "$blas/libopenblas.so.0" ] || {
    echo "build-febio.sh: METIS and OpenBLAS with OpenMP are needed: sudo apt install libmetis-dev libopenblas0-openmp, or GF_FEBIO_ROOT" >&2
    exit 1
}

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
    tarball="$build/MUMPS_$mumps_version.tar.gz"
    for from in "$mumps_url" "$mumps_also"; do
        echo "$mumps_sha  $tarball" | sha256sum -c --quiet - 2>/dev/null && break
        curl -fsSL --max-time 300 -o "$tarball" "$from" || true
    done
    echo "$mumps_sha  $tarball" | sha256sum -c --quiet - || { echo "build-febio.sh: no MUMPS $mumps_version as pinned" >&2; exit 1; }
    rm -rf "$build/mumps"
    mkdir -p "$build/mumps"
    tar xzf "$tarball" -C "$build/mumps" --strip-components=1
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

metis="$at/libmetis.so"
[ -e "$metis" ] || metis=/usr/lib/x86_64-linux-gnu/libmetis.so.5  # unpacked: its link leads to the package beside it
# MUMPS's own makefile, its double precision alone, without MPI, to be linked into FEBio's library.
rm -rf "$build/mumps-obj"
cp -a "$build/mumps" "$build/mumps-obj"
rm -rf "$build/mumps-obj/debian"
cat >"$build/mumps-obj/Makefile.inc" <<END
LPORDDIR = \$(topdir)/PORD/lib/
IPORD = -I\$(topdir)/PORD/include/
LPORD = -L\$(LPORDDIR) -lpord
IMETIS = -I$root/usr/include
LMETIS = $metis
ORDERINGSF = -Dpord -Dmetis
ORDERINGSC = \$(ORDERINGSF)
LORDERINGS = \$(LMETIS) \$(LPORD)
IORDERINGSC = \$(IMETIS) \$(IPORD)
LIBEXT = .a
LIBEXT_SHARED = .so
OUTC = -o
OUTF = -o
RM = rm -f
CC = gcc
FC = gfortran
FL = gfortran
AR = ar vr 
RANLIB = ranlib
INCSEQ = -I\$(topdir)/libseq
LIBSEQ = -L\$(topdir)/libseq -lmpiseq
LIBBLAS = $blas/libopenblas.so.0
LIBOTHERS = -lpthread
CDEFS = -DAdd_
OPTF = -O3 -fopenmp -fPIC -fallow-argument-mismatch $neutral
OPTC = -O3 -fopenmp -fPIC $neutral
OPTL = -O3 -fopenmp
INCS = \$(INCSEQ)
LIBS = \$(LIBSEQ)
LIBSEQNEEDED = libseqneeded
END
quietly "$build/mumps.log" make -C "$build/mumps-obj" -j "$jobs" prerequisites
quietly "$build/mumps.log" make -C "$build/mumps-obj/src" -j "$jobs" d
of="$build/mumps-obj"
extra="$of/lib/libmumps_common.a;$of/lib/libpord.a;$of/libseq/libmpiseq.a;$metis;$blas/libopenblas.so.0;gfortran;gomp"
# OpenBLAS with OpenMP is found by its folder, whichever one the computer uses otherwise; an unpacked one
# through febio4's path only if that is the older, inherited kind.
link="-Wl,--disable-new-dtags"
other=":$blas${root:+:$at}"
set -- -DMUMPS_INC="$of/include" -DMUMPS_LIB="$of/lib/libdmumps.a" "-DMUMPS_EXTRA_LIBS=$extra"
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
cp "$build/mumps/LICENSE" "$prefix/share/doc/febio/MUMPS-LICENSE"
cp "$build/mumps/doc/CeCILL-C_V1-en.txt" "$prefix/share/doc/febio/"
"$prefix/bin/febio4" -info </dev/null >"$build/version.txt" 2>&1 || true
grep -q "FEBio version" "$build/version.txt" || {
    echo "build-febio.sh: the FEBio built does not start:" >&2
    head -5 "$build/version.txt" >&2
    exit 1
}
# Nothing of this computer in it, unless what it needs lies here.
if [ -z "$root" ] && strings "$prefix/bin/febio4" "$prefix"/lib/*.so | grep -nF -e "$here" -e "${HOME:-/nonexistent}/" >"$build/names.txt"; then
    echo "build-febio.sh: this build names the computer it was made on:" >&2
    head -5 "$build/names.txt" >&2
    exit 1
fi
if ldd "$prefix/bin/febio4" | grep -iE 'mkl|iomp|levmar|not found' >&2; then
    echo "build-febio.sh: this build needs what it may not" >&2
    exit 1
fi
ldd "$prefix/bin/febio4" | grep -q "$blas/libopenblas.so.0" || {
    echo "build-febio.sh: this build would take another OpenBLAS, and be slow" >&2
    exit 1
}
printf '%s\n' "$want" >"$stamp"
echo "FEBio in $prefix/bin/febio4"
