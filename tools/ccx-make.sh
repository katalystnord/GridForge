#!/bin/sh
# ccx-make.sh -- build ccx 2.23 from its unpacked source and SPOOLES 2.2's:
# the one recipe, for tools/build-ccx.sh and the .deb (packaging/debian).
#
#   tools/ccx-make.sh SPOOLES_DIR CCX_SRC_DIR OUT
#
# SPOOLES_DIR holds spooles.2.2.tgz unpacked; CCX_SRC_DIR is ccx_2.23/src;
# OUT is the ccx built. ARPACK, LAPACK and BLAS are the system's.
#
# As found building with gcc and gfortran 15 (2026-11-18): SPOOLES is
# pre-ANSI C (-std=gnu89 -fcommon); ccx's C needs the errors gcc 14 and
# 15 added turned back into warnings, its Fortran -fallow-argument-mismatch.
# Checked: the bent dogbone (examples/dogbone-bend) gives the same tip
# deflection and reaction to the last digit printed as FreeCAD's ccx 2.23,
# and every fixture deck the same results (tools/ccx-check-fixtures.py).
#
# On Windows the same recipe runs in MSYS2's UCRT64 shell, with its gcc,
# gfortran, ARPACK, LAPACK and BLAS (docs/windows-installer.md, step 1):
# the program is copied to OUT.exe there, and MinGW has no libc to name. One edit
# there, as MSYS2's own package makes it (ccx_mingw.patch): ccx_2.23.c and
# ccx_2.23step.c open with "#ifdef __WIN32 _set_output_format(...)", a
# call outside any function, which gcc 15 refuses. It asked the old msvcrt
# for two-digit exponents; UCRT writes two digits already, so taking it out
# changes no output (tools/ccx-check-fixtures.py compares the text too).
# On Linux the source is built as released.
#
# On macOS (docs/macos-installer.md, question 1: David chose this recipe,
# 2026-12-22) it runs in the conda-forge environment the ports build
# uses, with its gfortran, ARPACK and the reference BLAS and LAPACK
# (netlib); its gfortran brings its gcc, which is the C compiler there
# (ports run, 2026-12-22), so the flags are gcc's as on Linux. make
# looks for the -l libraries in that environment's lib, as .dylib; pthread
# and the maths library are in macOS's libSystem, which every program
# links, and are no files make could find, so they are not named.
# tools/build-ccx.sh then copies the libraries ccx loads beside it.
set -eu
spooles=$(CDPATH= cd -- "$1" && pwd)
src=$(CDPATH= cd -- "$2" && pwd)
out=$3
jobs=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
fc=gfortran
syslibs="-lpthread -lm"
case $(uname -s) in
    MINGW*|MSYS*|UCRT*|CLANG*) exe=.exe; libc= ;;
    Darwin)
        exe=; libc=; syslibs=
        : "${CONDA_PREFIX:?ccx-make.sh: on macOS, run in the conda-forge environment}"
        # On the compiler's line, not in LIBS: make takes LIBS's words
        # as files to make, all but -l
        fc="${FC:-gfortran} -L$CONDA_PREFIX/lib -Wl,-rpath,$CONDA_PREFIX/lib"
        [ -n "${SDKROOT:-}" ] || export SDKROOT="$(xcrun --show-sdk-path)"
        ;;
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
elif [ "$(uname -s)" = Darwin ]; then
    set -- VPATH="$CONDA_PREFIX/lib" .LIBPATTERNS="lib%.dylib lib%.a"
fi

if [ -n "$exe" ]; then
    for f in ccx_2.23.c ccx_2.23step.c; do
        grep -q '^_set_output_format(_TWO_DIGIT_EXPONENT);' "$src/$f" || {
            echo "ccx-make.sh: $f does not open with the call to take out" >&2
            exit 1
        }
        sed -i '/^_set_output_format(_TWO_DIGIT_EXPONENT);$/d' "$src/$f"
    done
fi

make -C "$spooles" lib CC=gcc OPTLEVEL="-O2 -std=gnu89 -fcommon -w" >"$spooles/build.log" 2>&1 || {
    tail -20 "$spooles/build.log" >&2
    exit 1
}
make -C "$src" -j"$jobs" "$@" CC=gcc FC="$fc" \
    CFLAGS="-Wall -O2 -g -I $spooles -DARCH=\"Linux\" -DSPOOLES -DARPACK -DMATRIXSTORAGE -DNETWORKOUT -std=gnu17 -Wno-error=return-mismatch -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration -Wno-error=int-conversion -w" \
    FFLAGS='-Wall -O2 -g -cpp -fallow-argument-mismatch -w' \
    LIBS="$spooles/spooles.a $arpack -llapack -lblas $syslibs $libc" \
    >"$src/build.log" 2>&1 || {
    # the compiler's errors and make's own, not the -Wno-error flags
    grep -E -m20 ' error: |Error: |undefined reference|\*\*\*' "$src/build.log" >&2
    tail -15 "$src/build.log" >&2
    exit 1
}
out=${out%.exe}$exe
mkdir -p "$(dirname -- "$out")"
cp "$src/ccx_2.23" "$out"   # MinGW's gcc adds no .exe: ".23" reads as one
"$out" -v 2>&1 | grep -q "Version 2.23" || {
    echo "ccx-make.sh: the ccx built does not say Version 2.23" >&2
    exit 1
}
