#!/bin/sh
# smoke-test.sh -- the AppImage, run as a user would: it says its version,
# and solves the box study with the ccx it carries (no GF_CCX, no ccx on
# PATH), and it carries the licences.
#
# Usage: tools/appimage/smoke-test.sh GridForge-<version>-x86_64.AppImage
set -eu

image=$(CDPATH= cd -- "$(dirname -- "$1")" && pwd)/$(basename -- "$1")
here=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
export APPIMAGE_EXTRACT_AND_RUN=1
# Each run unpacks itself there and leaves it: 370 MB in /tmp before 2026-12-24.
export TMPDIR="$work"
fail() { echo "FAIL: $*" >&2; exit 1; }

"$image" --version | grep -q '^GridForge ' || fail "--version does not say GridForge"
echo "ok: $("$image" --version | head -1)"

cd "$work"
"$image" --appimage-extract >/dev/null
root="$work/squashfs-root"
kit="$root/usr/lib/gridforge/toolkits/calculix"
[ -x "$kit/ccx" ] || fail "no ccx beside the CalculiX adapter"
[ -f "$root/usr/share/doc/ccx/gpl-2.0.txt" ] || fail "ccx's licence is not carried"
[ -f "$root/usr/share/doc/gridforge/NOTICE" ] || fail "GridForge's NOTICE is not carried"
[ -f "$root/usr/share/doc/gridforge/licenses/MIT.txt" ] || fail "the license texts NOTICE names are not carried"

# Each adapter finds its libraries in the AppImage, not on the system: the
# Gmsh one did not, and started only where Qt and VTK were installed (review
# 2026-12-26). The C library and the driver are the system's (make-appimage.sh).
for adapter in calculix/gf-calculix gmsh/gf-gmsh openfoam/gf-openfoam opencfs/gf-opencfs; do
    program="$root/usr/lib/gridforge/toolkits/$adapter"
    [ -x "$program" ] || fail "no $adapter in the AppImage"
    outside=$(ldd "$program" | grep -E 'not found|=> /(usr/)?lib.*/lib(Qt6|vtk|TK|ng|hdf5|tbb)' || true)
    [ -z "$outside" ] || { echo "$outside"; fail "$adapter takes libraries from outside the AppImage"; }
done
echo "ok: the four adapters find their libraries in the AppImage"

env -u GF_CCX PATH=/usr/bin:/bin "$root/usr/bin/gf-study" solve \
    "$here/tests/fixtures/calculix/box-setup/tension.json" "$here/tests/fixtures/step/box.step" \
    --size 5 --order 2 -o "$work/job" >"$work/solve.log" 2>&1 || { cat "$work/solve.log"; fail "the box was not solved"; }
grep -q "ccx started: $kit/ccx" "$work/solve.log" || { cat "$work/solve.log"; fail "not solved by the ccx it carries"; }
grep -q "solved by CalculiX Version 2.24" "$work/solve.log" || { cat "$work/solve.log"; fail "not CalculiX 2.24"; }
echo "ok: the box solved by the ccx it carries (CalculiX 2.24)"

cfs="$root/usr/lib/gridforge/toolkits/opencfs/cfs"
[ -x "$cfs" ] || fail "no openCFS beside its adapter"
[ -f "$root/usr/share/doc/opencfs/parts/openblas/LICENSE" ] || fail "the licenses of openCFS's parts are not carried"
cp -R "$here/examples/copper-busbar" "$work/busbar"
rm -rf "$work"/busbar/job* "$work"/busbar/steps
env -u GF_CFS -u CFS_SCHEMA_ROOT PATH=/usr/bin:/bin "$root/usr/bin/gf-study" run "$work/busbar" >"$work/busbar.log" 2>&1 \
    || { cat "$work/busbar.log"; fail "the busbar was not solved"; }
grep -q "openCFS started: $cfs" "$work/busbar.log" || { cat "$work/busbar.log"; fail "not solved by the openCFS it carries"; }
echo "ok: the busbar solved by the openCFS it carries"
