# box-tension: the box pulled, solved by OpenFOAM® 14

The 10 x 20 x 30 mm box (`tests/fixtures/step/box.step`) meshed at 5 mm
in linear tetrahedra (229 of them, 96 nodes) by GridForge's mesher, its
polyhedral dual (96 cells) written as a case, with the set-up of
`tests/fixtures/studies/box-tension` (symmetry on faces 1, 3 and 5; face
2 moved 0.01 mm in x, free across; steel, E = 210000 MPa, nu = 0.3) as
`openfoam/SolidCase` writes it, and solved by the OpenFOAM Foundation's
OpenFOAM 14 (build 14-a4867fc914c1, its package for Ubuntu 26.04),
`foamRun`, solver module `solidDisplacement`, on 2026-12-12: 52
corrections to a displacement residual under 1e-6, "Max sigmaEq =
210002272.31358752" (Pa).

Kept: the case that made it (`0/`, `constant/`, `system/`) and the
solution, `1/D` and `1/sigma`, as OpenFOAM wrote them. Not kept: its log,
which names the machine and the folder it ran in.

## The hand answer

As `tests/fixtures/calculix/box-gfmesh`: uniaxial tension, so
everywhere u = (0.001 x, -0.0003 y, -0.0003 z) mm, sxx = 210 MPa and
every other stress component 0. At OpenFOAM's own cell centres (`C`, by
`foamPostProcess -func writeCellCentres`, not kept) the displacements
are within 8.6e-7 mm of it and the stresses within 0.01 MPa.

## OpenFOAM

This offering is not approved or endorsed by OpenCFD Limited, producer
and distributor of the OpenFOAM software via www.openfoam.com, and owner
of the OPENFOAM® and OpenCFD® trade marks.
