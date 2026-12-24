# test-temp.sh -- sourced by the scripts that run the suite: the tests'
# temporary folders go in /var/tmp, on disk. In /tmp, which on many computers
# is memory, those of runs stopped midway stayed until the computer was
# started again (22 of them on 2026-12-24). Not in the build folder: on a
# spinning disk the walkthrough took more than twice as long there, and was
# ended at its time limit. A TMPDIR already set is left as it is.
#
# What a stopped run left is cleared once it is a day old, so that no other
# run's is taken from it.
if [ -z "${TMPDIR:-}" ] && [ -d /var/tmp ]; then
    tests_tmp="/var/tmp/gridforge-tests-$(id -u)"
    if mkdir -p -m 700 "$tests_tmp" && [ -O "$tests_tmp" ] && [ ! -L "$tests_tmp" ]; then
        export TMPDIR="$tests_tmp"
        find "$tests_tmp" -mindepth 1 -maxdepth 1 -mtime +0 -exec rm -rf {} +
    fi
fi
