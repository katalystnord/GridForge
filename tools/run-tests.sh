#!/bin/sh
# run-tests.sh -- the whole suite, in one command.
#
# This is GridForge's `npm test`: "run the tests" is one thing a person, a
# hook or CI can do without knowing which build directory is current or
# which tests need a display.
#
# There is one half only. GridForge builds against no other project's
# checkout (SurView, OpenCorr and GridForge are independent kits), so there
# is no pinned engine suite to run beside it.
#
# Usage: tools/run-tests.sh [-q]
#   -q  quieter: only failures and the summary.
#
# Exits 0 only if every test passes.

set -eu
. "$(dirname -- "$0")/limited.sh"

here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$here/build-ninja"

quiet=0
[ "${1:-}" = "-q" ] && quiet=1
say() { [ "$quiet" -eq 1 ] || printf '%s\n' "$*"; }

# No display handling here on purpose: the walkthrough tests carry their own
# private X server (tests/CMakeLists.txt), so the suite is headless however
# it is started.

say "=== No em-dashes ==="
"$here/tools/check-no-em-dashes.sh"

say "=== Netgen, the pinned meshing engine (built only when its commit changes) ==="
"$here/tools/build-netgen.sh"

say "=== Building GridForge and its tests ==="
cmake -S "$here" -B "$build" -G Ninja >/dev/null
cmake --build "$build" --parallel "${GF_BUILD_JOBS:-12}"

say ""
say "=== GridForge test suite ==="
. "$here/tools/test-temp.sh"
status=0
( cd "$build" && ctest --output-on-failure ) || status=$?

echo ""
if [ "$status" -eq 0 ]; then
    echo "ALL TESTS PASSED"
    exit 0
fi
echo "FAILED: GridForge test suite"
exit 1
