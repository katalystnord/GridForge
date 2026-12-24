# Turbulent flow in a round pipe, solved by OpenFOAM®

Water through a smooth, straight round pipe, 10 mm bore and 600 mm (60
diameters) long along z, coming in at the inlet (face 3, z = 0) at
10.05 m/s and leaving at the outlet (face 2) at a pressure of 0. The
Reynolds number U D / nu is 100,000: turbulent, solved by the k-omega SST
model (`"turbulence": "k-omega SST"` on the step), with 5 % turbulence
coming in, the default.

Five wall layers from 0.15 mm put the first cells at y+ 34 on average, where
the wall law holds (30 to 300).

    GF_FOAMRUN=/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun \
        ../../build-ninja/src/gf-study run .

## The hand answer

Prandtl's law for smooth pipes, 1 / sqrt(f) = 2 log10(Re sqrt(f)) - 0.8,
gives f = 0.01799 at Re = 100,000, and the pressure falls along the pipe by

    dp/dz = f rho U^2 / (2 D) = 9.069e-5 MPa per mm

once the flow has settled. That takes most of this pipe, so the comparison
is made over its last nine diameters, z = 500 to 590 mm.

## What it gave (2026-12-23)

OpenFOAM 14 (build 14-a4867fc914c1), on this machine:
8.838e-5 MPa per mm, 2.6 % under Prandtl's law; 736 iterations, the pressure
drop moving 0.008 % over the last tenth of them.
The study takes about three minutes here.

The test `openfoam_solves_the_turbulent_pipe_example_to_prandtls_law` runs
it and holds it to 4 %.

## How fine at the wall?

Finer is not better here, short of very fine. The friction of a settled
flow, against Prandtl's law, in OpenFOAM (each pipe's outflow fed back in
at its inlet, twice: 180 diameters in all):

| Re | y+, average | friction |
|---|---|---|
| 100,000 | 34 | 1.8 % low |
| 100,000 | 1.1 | 8.1 % low |
| 10,000 | 1.2 | 3.2 % low |

`wall-spacing.py` solves the same model in one dimension, where any spacing
takes a second, and finds the same. At Re = 100,000:

| y+ of the first cell's centre | friction |
|---|---|
| 0.1 | 0.1 % low |
| 0.2 | 1.4 % low |
| 1 | 7.3 % low |
| 3 | 8.9 % low |
| 5 | 3.0 % high |
| 9 | 21 % high |
| 20 | 3.7 % high |
| 30 | 0.0 % |
| 60 | 3.2 % low |
| 98 | 4.1 % low |

At y+ 1 the model is not at fault, but the cells closest to the wall:
omega rises there as one over the distance squared, too steeply for them.
With the wall's cell held on the exact curve, the three above it come out
58, 50 and 39 % too high (growth 1.2), and that much omega damps the
turbulence. So GridForge warns from y+ 0.2 to 30, and over 300.

### Would another value at the wall mend it?

Up to y+ 1, yes; from 3, no. `wall-value.py` solves a thin wedge of the
settled flow in OpenFOAM 14, the value omegaWallFunction holds at the wall
multiplied by a factor (2026-12-24; growth 1.2, friction against Prandtl's
law):

| Re | y+ | as OpenFOAM has it | halved |
|---|---|---|---|
| 100,000 | 0.2 | 0.5 % low | 0.8 % high |
| 100,000 | 0.5 | 3.5 % low | 0.5 % low |
| 100,000 | 1 | 6.4 % low | 0.7 % low |
| 100,000 | 2 | 7.8 % low | 2.8 % high |
| 100,000 | 3 | 7.4 % low | 17 % high |
| 500,000 | 1 | 6.2 % low | 1.2 % low |
| 500,000 | 3 | 7.2 % low | 14 % high |
| 10,000 | 1 | 2.7 % low | 4.2 % high |

At Re 10,000 as OpenFOAM has it, y+ 0.2 gives 3.9 % high, so there the halved
value is nearer the model's own answer, not nearer Prandtl's. Growths of 1.1
and 1.3 give the same picture. The wall function's `blended` switch does
not help from y+ 3 to 12.

GridForge leaves the value as OpenFOAM has it: a mesh's y+ is known only
once the flow is solved, and at y+ 3 the change does more harm than it mends
at 1.

These are figures for a straight pipe. Where a flow comes away from the
wall, as behind a bluff body, a wall law is less to be trusted, and nothing
here has measured by how much.

`Water.FCMat` is FreeCAD's own card
(`src/Mod/Material/Resources/Materials/Fluid/Water.FCMat`), by Qingfeng
Xia, LGPL-2.1-or-later, copied unchanged.
