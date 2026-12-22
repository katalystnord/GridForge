# Laminar flow in a round pipe, solved by OpenFOAM®

GridForge's first flow: water through a straight round pipe, 10 mm bore
(radius R = 5 mm) and 200 mm long along z, coming in at the inlet (face 3,
z = 0) at a uniform U = 10 mm/s and leaving at the outlet (face 2,
z = 200) at a pressure of 0; the pipe's wall (face 1) holds the water
still. Water from FreeCAD's own card (`Water.FCMat`, at 20 degrees C):
998 kg/m^3, kinematic viscosity 1.005 mm^2/s. The Reynolds number
U D / nu is 99.5: laminar.

The geometry is the water itself (`pipe.step`, from `pipe.geo` by Gmsh):
for a flow inside a part, the solid given is the space the fluid fills.
The mesh is 0.7 mm linear tetrahedra; OpenFOAM solves on their
polyhedral dual (a cell for each node), steady, incompressible and
laminar (its incompressibleFluid solver module, by the OpenFOAM toolkit,
`gf-openfoam`).

    GF_FOAMRUN=/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun \
        ../../build-ninja/src/gf-study run .

## The hand answer

Hagen-Poiseuille, for the flow once it is developed: the velocity a
paraboloid, u(r) = 2U (1 - r^2 / R^2), 20 mm/s on the axis; the pressure
falling along the pipe by

    dp/dz = 8 rho nu U / R^2 = 8 x 9.98e-10 x 1.005 x 10 / 25
          = 3.2096e-9 MPa per mm (0.0032096 Pa/mm).

The flow comes in flat and takes an entrance length of about
0.06 Re D = 60 mm to develop, so the comparison is made over z = 80 to
180 mm, by a line fitted to the pressure at the nodes within 1 mm of the
axis, and by the speed at the nodes within 0.35 mm of it.

The pressure drop from the inlet to the outlet is not compared: on top
of Hagen-Poiseuille's 6.42e-7 MPa over the 200 mm, it holds the
entrance's extra drop, and the corner where a flat inlet meets a wall
that holds the water still is singular, so that extra grows as the mesh
is made finer (1.27, 1.42 and 1.52 times rho U^2 / 2 at 1, 0.7 and
0.5 mm). It is reported, not checked.

## What it gave (2026-12-13)

OpenFOAM 14 (build 14-a4867fc914c1, the OpenFOAM Foundation's package
for Ubuntu 26.04), on this machine:

| mesh | cells | iterations | pressure gradient | against Hagen-Poiseuille | centre speed | inlet to outlet |
|---|---|---|---|---|---|---|
| 1 mm | 12939 | 128 | 3.2135e-9 MPa/mm | +0.12 % | 20.01 mm/s | 7.052e-7 MPa |
| 0.7 mm (this study) | 49055 | 130 | 3.2006e-9 MPa/mm | -0.28 % | 19.92 mm/s | 7.128e-7 MPa |
| 0.5 mm | 92867 | 132 | 3.2009e-9 MPa/mm | -0.27 % | 19.94 mm/s | 7.176e-7 MPa |

The 0.7 mm study takes about 40 s here, 11 s of it meshing. What comes in
goes out: 782.849 mm^3/s through both ends, a little under
pi R^2 U = 785.40 mm^3/s because the mesh's round face is made of flat
facets, its area 0.3 % under the circle's.

`gf-study converge examples/pipe-flow -o DIR` says how far the drop can be
trusted against the mesh. From 2 mm with a ratio of 1.4 (30 s, the test
`openfoam_checks_the_pipe_flow_against_the_mesh`): 7.052e-7 MPa on the
finest, converging at order 1.6, within 6.6 % of its value at zero element
size.

One setting was found by this example: linearUpwind convection with its
gradient by Gauss's theorem (OpenFOAM's tutorials' choice, on block
meshes) put the gradient 1.39 % over Hagen-Poiseuille on the polyhedral
dual's skewed cells; by least squares, 0.28 % under. Central differencing
gave +0.05 % in 333 iterations, LUST +0.35 % in 220. GridForge writes
linearUpwind with least squares.

The test `openfoam_solves_the_pipe_flow_example_to_hagen_poiseuille`
runs this study and holds it to 1 %.

`Water.FCMat` is FreeCAD's own card
(`src/Mod/Material/Resources/Materials/Fluid/Water.FCMat`), by Qingfeng
Xia, LGPL-2.1-or-later, copied unchanged.
