# box-gmsh-*: Gmsh's meshes, written by GridForge, solved by ccx

The 10 x 20 x 30 mm box of `tests/fixtures/gmsh`, meshed by Gmsh 4.14.0
with each kind of element a CalculiX deck takes, written to a deck by
GridForge with its physical groups as the sets:

    gf-study convert tests/fixtures/gmsh/box-<mesh>/box.msh --inp

gives `box.inp`, kept here as `mesh.inp`. `tension.inp`, written by hand
and the same in every folder, includes it; ccx 2.23 (built from its
released source by `tools/build-ccx.sh`: `CCX=build-ccx/install/bin/ccx
make.sh`) solved each on 2026-11-28.

| folder | mesh | elements | nodes |
|---|---|---|---|
| box-gmsh-hex8 | box-hex8 | 24 C3D8 | 60 |
| box-gmsh-hex20 | box-hex20 | 24 C3D20 | 193 |
| box-gmsh-prism6 | box-prism6 | 48 C3D6 | 60 |
| box-gmsh-prism15 | box-prism15 | 48 C3D15 | 223 |
| box-gmsh-tet10 | box-tet10 | 897 C3D10 | 1736 |

## The hand answer

Fixed (x = 0) is held in x and Pulled (x = 10) pulled 0.01 mm in x. The
corner Origin is held in every direction and Edge (y = z = 0) in y and z,
as uniaxial tension leaves them. Those still let the box turn about the
x axis, so the top (z = 30, the unnamed group Gmsh calls
PhysicalSurface77) is moved -0.009 mm in z, which is what the hand answer
gives it. Steel, E = 210000 MPa, nu = 0.3. Uniaxial tension, so at every
node:

| quantity | by hand |
|---|---|
| ux, uy, uz | 0.001 x, -0.0003 y, -0.0003 z |
| stress | sxx = E * 0.001 = 210 MPa; every other component 0 |
| reaction on Pulled | 210 MPa * 20 mm * 30 mm = 126000 N in x |

The field is linear in x, y and z, so every one of these elements holds
it exactly: a wrong answer is a wrong deck, not a coarse mesh.

## What the files hold

- The reaction (`tension.dat`, `*NODE PRINT, TOTALS=ONLY`): 1.260000E+05
  in every folder.
- Displacements as the hand answer to the .frd's six digits, sxx 210 to
  1e-4 of it, the other components below 1e-3 (test_gmsh_to_ccx).
- `ccx.log` shows no warning.

## Why the node order is right

Each element's nodes are put from Gmsh's order into VTK's when the mesh
is read (src/gmsh/MshToVtk.cpp, proven by the fixtures of
tests/fixtures/gmsh) and from VTK's into ccx's when the deck is written
(src/calculix/InpWriter.cpp). Each wrong order tried on 2026-11-28 (a
wedge not turned over, a hexahedron upside down, the quadratic ones'
middle nodes in the .frd's order) made ccx stop with "nonpositive
jacobian", and a C3D20 written on one line made it refuse the line: ccx
reads at most 16 entries on a line (elements.f).
