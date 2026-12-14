#!/bin/sh
# A case GridForge writes, checked by OpenFOAM's own checkMesh where
# OpenFOAM is installed (the OpenFOAM Foundation's package, /opt/openfoamN,
# or an environment already set up); skipped elsewhere (exit 77, as CI).
# gf-study meshes, says the case is sound and its measures; checkMesh must
# say "Mesh OK." and the same measures, to the places gf-study gives them.
#
#   run-checkmesh.sh GF_STUDY OUT_DIR CASE_NAME -- MESH_ARGS...
#
# OpenFOAM's environment (etc/bashrc) is read with ParaView_TYPE=none:
# with ParaView "system" it runs pvdataserver --version for the version,
# and Ubuntu 26.04's pvdataserver never returns (seen 2026-12-11).
set -u
gf=$1
out=$2
name=$3
shift 4

bashrc=""
if ! command -v checkMesh >/dev/null 2>&1; then
    for f in /opt/openfoam*/etc/bashrc; do
        [ -f "$f" ] && bashrc=$f
    done
    if [ -z "$bashrc" ]; then
        echo "no OpenFOAM here: skipped"
        exit 77
    fi
fi

rm -rf "$out"
mkdir -p "$out"
if ! "$gf" mesh "$@" -o "$out" >"$out/gf-study.log" 2>&1; then
    echo "gf-study failed:"
    cat "$out/gf-study.log"
    exit 1
fi
sound=$(grep -m1 "^  sound:" "$out/gf-study.log")
if [ -z "$sound" ]; then
    echo "gf-study said nothing of the case's soundness:"
    cat "$out/gf-study.log"
    exit 1
fi

if [ -n "$bashrc" ]; then
    bash -c "source '$bashrc' ParaView_TYPE=none >/dev/null 2>&1; checkMesh -case '$out/$name'" \
        </dev/null >"$out/checkMesh.log" 2>&1
else
    checkMesh -case "$out/$name" </dev/null >"$out/checkMesh.log" 2>&1
fi
version=$(grep -m1 -E "^(Version|Build) *:" "$out/checkMesh.log" | sed 's/  */ /g')
echo "checkMesh ($version) on $name"
if ! grep -q "^Mesh OK\.$" "$out/checkMesh.log"; then
    echo "checkMesh did not say Mesh OK:"
    sed -n '/Checking geometry/,$p' "$out/checkMesh.log"
    exit 1
fi

# gf-study's: "non-orthogonality X degrees at most, Y on average[...];
# skewness S at most; aspect ratio A at most"
ours=$(echo "$sound" | sed -E 's/.*non-orthogonality ([0-9.]+) degrees at most, ([0-9.]+) on average.*skewness ([0-9.]+) at most; aspect ratio ([0-9.]+) at most.*/\1 \2 \3 \4/')
theirs=$(awk '
    /Mesh non-orthogonality Max:/ { mx = $4; av = $6 }
    /Max skewness =/ { sk = $4 }
    /Max aspect ratio =/ { ar = $5 }
    END { printf "%.1f %.1f %.2f %.3g\n", mx, av, sk, ar }' "$out/checkMesh.log")
echo "  gf-study:  $ours (non-orthogonality at most, on average; skewness; aspect ratio)"
echo "  checkMesh: $theirs"
# The aspect ratio as gf-study prints it (Qt's 'g', 3 places). Both lines
# are four numbers with one space between, so they are compared whole
# (plain sh: Windows starts this through Git's sh).
if [ "$ours" != "$theirs" ]; then
    echo "the measures differ"
    exit 1
fi
echo "Mesh OK, and the same measures"
