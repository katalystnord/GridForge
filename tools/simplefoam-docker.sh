#!/bin/sh
# simplefoam-docker.sh: OpenCFD's simpleFoam from its official container
# image, for testing GridForge's cases for that line of OpenFOAM® where it is
# not installed. Takes "-case FOLDER", as simpleFoam does:
#
#     GF_SIMPLEFOAM=$PWD/tools/simplefoam-docker.sh gf-study run STUDY
#
# or, for a flow over time, its pimpleFoam: whichever the case names.
#
# The image is not fetched by itself (docker pull opencfd/openfoam-default:2512).
[ "$1" = "-case" ] && [ -d "$2" ] || { echo "usage: $0 -case FOLDER" >&2; exit 2; }
case_dir=$(cd "$2" && pwd)
exec docker run --rm --init --pull never --network none --user "$(id -u):$(id -g)" \
    -v "$case_dir:$case_dir" -w "$case_dir" --entrypoint bash \
    "${GF_OPENFOAM_IMAGE:-opencfd/openfoam-default:2512}" \
    -c '. /usr/lib/openfoam/openfoam*/etc/bashrc; exec "$(foamDictionary -case "$1" -entry application -value system/controlDict)" -case "$1"' simpleFoam "$case_dir"
