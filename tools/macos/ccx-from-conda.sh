#!/bin/bash
# ccx-from-conda.sh -- the ccx GridForge.app carries, taken from the
# conda-forge environment the macOS build uses (package calculix 2.23,
# build 8: docs/macos-installer.md, question 1; David switched to it on
# 2026-12-22), into build-ccx/install as tools/build-ccx.sh lays out
# Linux's and Windows's: bin/ccx, the libraries it loads in lib (followed
# from each to the next), share/doc/ccx with its license and where it came
# from. tools/macos/fix-bundle.py makes it load only those and signs it ad
# hoc; the app's install points it at Frameworks (CMakeLists.txt).
#
#   tools/macos/ccx-from-conda.sh    (in the activated environment)
set -euo pipefail
here="$(cd "$(dirname "$0")/../.." && pwd)"
prefix="$here/build-ccx/install"
: "${CONDA_PREFIX:?ccx-from-conda.sh: run in the conda-forge environment}"

fail() { echo "ccx-from-conda.sh: $*" >&2; exit 1; }

meta="$(ls "$CONDA_PREFIX"/conda-meta/calculix-2.23-*.json 2>/dev/null | head -1)"
[ -n "$meta" ] || fail "no calculix 2.23 in $CONDA_PREFIX"
[ -x "$CONDA_PREFIX/bin/ccx" ] || fail "no ccx in $CONDA_PREFIX/bin"

rm -rf "$prefix"
mkdir -p "$prefix/bin" "$prefix/lib" "$prefix/share/doc/ccx"
cp "$CONDA_PREFIX/bin/ccx" "$prefix/bin/ccx"
chmod u+w "$prefix/bin/ccx"

# Every library outside macOS's own that ccx loads, and that those load
todo="$prefix/bin/ccx"
while [ -n "$todo" ]; do
    next=
    for f in $todo; do
        for dep in $(otool -L "$f" | tail -n +2 | awk '{ print $1 }'); do
            case $dep in /usr/lib/*|/System/*) continue ;; esac
            name="$(basename "$dep")"
            [ -e "$prefix/lib/$name" ] && continue
            [ -e "$CONDA_PREFIX/lib/$name" ] || fail "$f loads $dep, not found in $CONDA_PREFIX/lib"
            cp -L "$CONDA_PREFIX/lib/$name" "$prefix/lib/$name"
            chmod u+w "$prefix/lib/$name"
            next="$next $prefix/lib/$name"
        done
    done
    todo="$next"
done
ls "$prefix/lib"
python3 "$here/tools/macos/fix-bundle.py" "$prefix" "$prefix/lib"

# Its license, and the package it is: name, version, build, where from
cp "$here/licenses/GPL-2.0-only.txt" "$prefix/share/doc/ccx/gpl-2.0.txt"
python3 - "$meta" > "$prefix/share/doc/ccx/conda-forge.txt" <<'EOF'
import json, sys
m = json.load(open(sys.argv[1]))
print(f"ccx is conda-forge's package {m['name']} {m['version']}, build {m['build']},")
print(f"from {m.get('url', m.get('channel', 'conda-forge'))}")
print("built by its recipe, https://github.com/conda-forge/calculix-feedstock,")
print("which patches ccx's released source (recipe/recipe.yaml lists the patches).")
EOF
cat "$prefix/share/doc/ccx/conda-forge.txt"
# Kept whole and then searched: grep -q in a pipe under pipefail fails
# when it stops reading before ccx has written everything.
status=0
said="$("$prefix/bin/ccx" -v 2>&1)" || status=$?
echo "ccx -v (exit status $status):"
echo "$said"
case "$said" in
  *"Version 2.23"*) ;;
  *) fail "the ccx taken does not say Version 2.23" ;;
esac
echo "ccx 2.23 in $prefix/bin/ccx"
