#!/bin/bash
# smoke-test.sh -- GridForge.app run as a user's Mac would run it
# (docs/macos-installer.md, steps 2 and 4): the build's conda-forge
# libraries moved out of reach first, so only what the app carries can
# load. It says its version, it meshes the box with Netgen and
# OpenCASCADE, the window opens and stays open, it carries its licenses
# and Qt's plugins, and its signature holds.
#
#   tools/macos/smoke-test.sh GridForge.app [HIDE_DIR]
#
# HIDE_DIR, if given, is moved aside while the app runs and put back after
# (the ports runner's conda-forge lib), so a load from it fails.
set -euo pipefail
app="$(cd "$1" && pwd)"
hide="${2:-}"
here="$(cd "$(dirname "$0")/../.." && pwd)"
contents="$app/Contents"

fail() { echo "FAIL: $*"; exit 1; }

if [ -n "$hide" ]; then
    mv "$hide" "$hide.away"
    trap 'mv "$hide.away" "$hide"' EXIT
fi
unset DYLD_LIBRARY_PATH DYLD_FALLBACK_LIBRARY_PATH QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH GF_CCX

version="$("$contents/MacOS/GridForge" --version)"
[[ "$version" =~ ^GridForge ]] || fail "--version said: $version"
echo "ok: $version"

for f in Info.plist Resources/qt.conf PlugIns/platforms/libqcocoa.dylib \
         PlugIns/iconengines/libqsvgicon.dylib MacOS/gf-study \
         lib/gridforge/toolkits/calculix/toolkit.json lib/gridforge/toolkits/calculix/gf-calculix \
         share/doc/gridforge/NOTICE share/doc/gridforge/LICENSE share/doc/gridforge/licenses/MIT.txt; do
    [ -e "$contents/$f" ] || fail "no $f"
done
codesign --verify --strict "$app" || fail "the signature does not hold"
echo "ok: the plugins, the CalculiX adapter and the licenses are in place; the ad hoc signature holds"
icon="$(/usr/libexec/PlistBuddy -c "Print :CFBundleIconFile" "$contents/Info.plist")"
[ -s "$contents/Resources/$icon" ] || fail "no icon: Info.plist names '$icon'"
[ "$(head -c 4 "$contents/Resources/$icon")" = icns ] || fail "Resources/$icon is not an icon"
echo "ok: the app's icon, Resources/$icon"

work="$(mktemp -d)"
"$contents/MacOS/gf-study" mesh "$here/tests/fixtures/step/box.step" --size 5 -o "$work" > "$work/mesh.log" 2>&1 \
    || { cat "$work/mesh.log"; fail "gf-study could not mesh the box"; }
grep -q "^wrote .*box.vtkhdf (a mesh: " "$work/mesh.log" || { cat "$work/mesh.log"; fail "no mesh written"; }
grep -q "mesher: Netgen" "$work/mesh.log" || { cat "$work/mesh.log"; fail "the mesh does not name Netgen"; }
echo "ok: the box meshed by the Netgen it carries"
rm -rf "$work"

"$contents/MacOS/GridForge" &
window=$!
sleep 20
kill -0 "$window" 2>/dev/null || { wait "$window" || true; fail "the window ended by itself"; }
kill "$window"; wait "$window" 2>/dev/null || true
echo "ok: the window opened and stayed open for 20 s"
