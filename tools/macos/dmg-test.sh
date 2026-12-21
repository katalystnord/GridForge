#!/bin/bash
# dmg-test.sh -- GridForge's disk image as a user gets it
# (docs/macos-installer.md, step 4): mounted, it holds GridForge.app and a
# link to Applications; the app is copied out of it, as a user drags it,
# and that copy passes smoke-test.sh; the image is then let go.
#
#   tools/macos/dmg-test.sh PACKAGES [HIDE_DIR]
#
# PACKAGES holds cpack's GridForge-*-macOS-*.dmg; HIDE_DIR as for
# smoke-test.sh.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
dmgs=("$1"/GridForge-*-macOS-*.dmg)
[ "${#dmgs[@]}" -eq 1 ] && [ -f "${dmgs[0]}" ] || { echo "FAIL: expected one .dmg in $1"; exit 1; }
dmg="${dmgs[0]}"
echo "the disk image: $(basename "$dmg") ($(du -m "$dmg" | cut -f1) MB)"

mnt="$(mktemp -d)"
hdiutil attach "$dmg" -nobrowse -readonly -mountpoint "$mnt" > /dev/null
trap 'hdiutil detach "$mnt" > /dev/null || true' EXIT
[ -d "$mnt/GridForge.app" ] || { ls -la "$mnt"; echo "FAIL: no GridForge.app in the image"; exit 1; }
[ "$(readlink "$mnt/Applications")" = "/Applications" ] || { ls -la "$mnt"; echo "FAIL: no link to Applications"; exit 1; }
echo "ok: the image holds GridForge.app and a link to Applications"

copy="$(mktemp -d)"
ditto "$mnt/GridForge.app" "$copy/GridForge.app"
hdiutil detach "$mnt" > /dev/null
trap - EXIT
"$here/smoke-test.sh" "$copy/GridForge.app" "${2:-}"
rm -rf "$copy"
