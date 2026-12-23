# limited.sh -- sourced first by the scripts that build and test
# (". tools/limited.sh"): the script starts itself again under a memory
# limit of its own, GF_MEMORY_MAX (24G; its files in /tmp counted, which on
# many computers are memory too). Over it, that run is ended and nothing
# else. Linux with systemd only; elsewhere the script goes on as it is.
#
# On 2026-12-23 our build, 22 compilers and 5 GB, was what ran a computer
# out of memory whose file manager already held 24.
#
# GF_BUILD_JOBS: how many files are compiled at a time.
if [ -z "${GF_LIMITED:-}" ]; then
    export GF_LIMITED=1
    if command -v systemd-run >/dev/null 2>&1 && systemd-run --user --scope --quiet true 2>/dev/null; then
        exec systemd-run --user --scope --quiet \
            -p MemoryMax="${GF_MEMORY_MAX:-24G}" -p MemorySwapMax=0 "$0" "$@"
    fi
fi
