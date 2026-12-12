# A plate with a hole, solved by OpenFOAM® and by CalculiX

The plate of `../plate-hole-refine` (20 mm wide, 100 mm long, 5 mm thick,
a 5 mm hole through its centre; a quarter of it by symmetry, half its
thickness; elastic steel, E = 210 GPa, Poisson's ratio 0.3; 10 kN along
its length, 2500 N on the quarter's end) solved two ways from one
set-up:

- `solve`: OpenFOAM's solid solver (solidDisplacement, by the OpenFOAM
  toolkit, `gf-openfoam`) on the polyhedral dual of linear tetrahedra
  (`mesh`): finite volumes, a cell for each node;
- `solve-ccx`: CalculiX on quadratic tetrahedra (`mesh-quadratic`):
  finite elements.

Both meshes are 1 mm, and 0.25 mm in a ball of 6 mm around the hole.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

OpenFOAM is found as its users set it up (foamRun on PATH, its
environment read), or by `GF_FOAMRUN` naming an installed foamRun
(`/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun` for the
OpenFOAM Foundation's package for Ubuntu).

## The hand answer

As in `../plate-hole-refine`: the net section's mean stress 133.3 MPa,
Heywood's stress concentration factor 2.422, a peak at the hole's crown
of 323 MPa.

## What it gave (2026-12-12)

OpenFOAM 14 (build 14-a4867fc914c1, the OpenFOAM Foundation's package
for Ubuntu 26.04) and ccx 2.23, on this machine:

| step | mesh | peak von Mises | largest displacement | time |
|---|---|---|---|---|
| `solve` (OpenFOAM, finite volumes) | 7064 cells (the dual of 32934 linear tetrahedra) | 341.0 MPa | 0.024603 mm | 3.4 s, 107 corrections |
| `solve-ccx` (CalculiX, finite elements) | 32934 quadratic tetrahedra, 49929 nodes | 322.7 MPa | 0.024603 mm | 19.2 s |

The displacements agree to six digits. The peak at the hole does not
yet: OpenFOAM's is 5.7 % over CalculiX's and Heywood's. A finite-volume
solution is a value per cell, at the cell's centre; GridForge carries
each to its node by the cell's least-squares gradient (exact where the
field is linear: the box in tension, to 2.3e-6 mm), and at a peak that
falls off this steeply the carry overshoots. Made finer at the hole
(0.125 mm, 27430 cells; not in this study):

| at the hole, 0.25 mm | 0.125 mm |
|---|---|
| carried to the nodes: 341.0 MPa | 333.3 MPa |
| at the cells' centres: 312.3 MPa | 317.6 MPa |

The two close in from either side of CalculiX's 322.7 as the cells get
smaller: for a peak stress, solve finer at it than CalculiX needs, or
read the finite-volume value as a bracket. OpenFOAM's own values vary
from cell to cell along the hole's crown (326.8, 341.0 and 338.9 MPa at
z = 0.3, 0.65 and 1.0 mm), which CalculiX's do not (319.7 to 321.0).

The reactions on the symmetry face Y0 total -2499.98 N, balancing the
2500 N on the end.

The same case solved twice gives the same files, byte for byte.

## OpenFOAM

This offering is not approved or endorsed by OpenCFD Limited, producer
and distributor of the OpenFOAM software via www.openfoam.com, and owner
of the OPENFOAM® and OpenCFD® trade marks.
