#!/bin/sh
# ccx-make.sh -- build ccx 2.24 from its unpacked source and SPOOLES 2.2's:
# the one recipe, for tools/build-ccx.sh and the .deb (packaging/debian).
#
#   tools/ccx-make.sh SPOOLES_DIR CCX_SRC_DIR OUT
#
# SPOOLES_DIR holds spooles.2.2.tgz unpacked; CCX_SRC_DIR is ccx_2.24/src;
# OUT is the ccx built. ARPACK, LAPACK and BLAS are the system's.
#
# As found building with gcc and gfortran 15 (2026-11-18, and 2.24 on 2026-12-25): SPOOLES is
# pre-ANSI C (-std=gnu89 -fcommon); ccx's C needs the errors gcc 14 and
# 15 added turned back into warnings, its Fortran -fallow-argument-mismatch.
# Checked: the bent dogbone (examples/dogbone-bend) gives the same tip
# deflection and reaction to the last digit printed as FreeCAD's ccx 2.23,
# and every fixture deck the same results (tools/ccx-check-fixtures.py).
#
# On Windows the same recipe runs in MSYS2's UCRT64 shell, with its gcc,
# gfortran, ARPACK, LAPACK and BLAS (docs/windows-installer.md, step 1):
# the program is copied to OUT.exe there, and MinGW has no libc to name.
# (2.23's two main files opened with a call MinGW's gcc 15 refuses, taken
# out here until 2.24 no longer had it.)
# The released source is built with GridForge's repairs in it, everywhere
# (tools/ccx-patches/README.md).
set -eu
spooles=$(CDPATH= cd -- "$1" && pwd)
src=$(CDPATH= cd -- "$2" && pwd)
patches=$(CDPATH= cd -- "$(dirname -- "$0")/ccx-patches" && pwd)
out=$3
jobs=$(nproc 2>/dev/null || echo 4)
case $(uname -s) in
    MINGW*|MSYS*|UCRT*|CLANG*) exe=.exe; libc= ;;
    *) exe=; libc=-lc ;;
esac
# ccx's Makefile names the -l libraries as prerequisites, which make looks
# for itself: on MSYS2 they are MinGW's import libraries (libarpack.dll.a)
# in $MINGW_PREFIX/lib, where make does not look unless told.
# ARPACK is linked from its static library there: MSYS2's DLL calls
# OpenBLAS, which moved the buckling factors in the 6th digit (2026-12-20);
# linked statically, its BLAS is the reference BLAS named here, as on Linux.
set --
arpack=-larpack
if [ -n "$exe" ]; then
    set -- VPATH="${MINGW_PREFIX:-/ucrt64}/lib" .LIBPATTERNS="lib%.dll.a lib%.a"
    arpack="${MINGW_PREFIX:-/ucrt64}/lib/libarpack.a"
fi

if [ ! -f "$src/.gridforge-repairs" ]; then
    for p in "$patches"/*.patch; do
        patch -p1 -d "$src" <"$p" || { echo "ccx-make.sh: $p does not fit" >&2; exit 1; }
    done
    : >"$src/.gridforge-repairs"
fi
if [ ! -f "$spooles/.gridforge-repairs" ]; then
    for p in "$patches"/spooles/*.patch; do
        patch -p1 -d "$spooles" <"$p" || { echo "ccx-make.sh: $p does not fit" >&2; exit 1; }
    done
    : >"$spooles/.gridforge-repairs"
fi

make -C "$spooles" lib CC=gcc OPTLEVEL="-O2 -std=gnu89 -fcommon -w" >"$spooles/build.log" 2>&1 || {
    tail -20 "$spooles/build.log" >&2
    exit 1
}
make -C "$src" -j"$jobs" "$@" CC=gcc FC=gfortran \
    CFLAGS="-Wall -O2 -g -I $spooles -DARCH=\"Linux\" -DSPOOLES -DARPACK -DMATRIXSTORAGE -DNETWORKOUT -std=gnu17 -Wno-error=return-mismatch -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration -Wno-error=int-conversion -w" \
    FFLAGS='-Wall -O2 -g -cpp -fallow-argument-mismatch -w' \
    LIBS="$spooles/spooles.a $arpack -llapack -lblas -lpthread -lm $libc" \
    >"$src/build.log" 2>&1 || {
    # the compiler's errors and make's own, not the -Wno-error flags
    grep -E -m20 ' error: |Error: |undefined reference|\*\*\*' "$src/build.log" >&2
    tail -15 "$src/build.log" >&2
    exit 1
}
out=${out%.exe}$exe
mkdir -p "$(dirname -- "$out")"
cp "$src/ccx_2.24" "$out"   # MinGW's gcc adds no .exe: ".23" reads as one
"$out" -v 2>&1 | grep -q "Version 2.24, with GridForge's repairs" || {
    echo "ccx-make.sh: the ccx built does not say Version 2.24 with its repairs" >&2
    exit 1
}
