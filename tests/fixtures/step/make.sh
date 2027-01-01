#!/bin/sh
# Writes the STEP fixtures from their .geo files with Gmsh (run once; the
# files are committed). dogbone.step is the benchmark's, copied from
# tools/mesh-bench/models.
set -eu
cd "$(dirname "$0")"
for g in box twoboxes overlapping plate ball column boxhole slanted torus shell pipe flange shoulder eccentric-tube rod loose-face-one loose-face-two sliver nearly dome round-bar pressed-bars quarter-ring film film-hole film-roll film-bend film-fold film-taper surface surface-bend; do gmsh "$g.geo" -0 -o "$g.step" >/dev/null; done
# tworoots.step: two bodies, each a root of the file (OpenCASCADE's writer).
c++ -std=c++17 -I/usr/include/opencascade tworoots.cpp -o /tmp/gf-tworoots \
    -lTKDESTEP -lTKXSBase -lTKPrim -lTKTopAlgo -lTKBRep -lTKG3d -lTKMath -lTKernel
/tmp/gf-tworoots
rm -f /tmp/gf-tworoots
# openbox.brep: a cube missing its top face, its open shell made a solid.
c++ -std=c++17 -I/usr/include/opencascade openbox.cpp -o /tmp/gf-openbox \
    -lTKPrim -lTKTopAlgo -lTKBRep -lTKG3d -lTKMath -lTKernel
/tmp/gf-openbox
rm -f /tmp/gf-openbox
