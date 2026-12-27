# A wire in a tube of iron: its magnetic field by hand

A copper wire of radius 5 mm carries 100 A inside a tube of iron, 10 to 15 mm
from its axis, with air between them and out to 20 mm; a slice 10 mm long
(`wire.geo`, through Gmsh into `wire.step`). The iron is taken as 1000 times as
magnetic as air. One magnetic field step (study spec 4.19), meshed at 3 mm,
quadratic, solved by openCFS. The iron conducts as well, and carries none of the
current: it is joined to nothing that does.

Open the folder in GridForge, mesh and Run; or without a window:

    tools/build-opencfs.sh      # once, from the repository's top
    GF_CFS=build-opencfs/install/bin/cfs build-ninja/src/gf-study run examples/wire-in-iron-tube

## The hand answers

The field runs in circles about the axis. With I the current, L the slice's length
and mu the permeability, 1000 times empty space's in the iron:

- outside the wire it is mu I / (2 pi r): 2 T where the iron begins, 4 mT at the
  wire's surface; inside the wire it grows evenly from 0 at the axis;
- its energy in a ring from a to b is mu I^2 L ln(b/a) / (4 pi), and in the wire
  mu I^2 L / (16 pi): 4.06696 mJ in all, 4.05465 of it in the iron;
- the inductance is twice that over I^2: 0.813391 micro-henry.

No field passes through the outside of the mesh. Here that is no approximation, as
the field runs along it; round a coil the air must reach several times its size.

## What it gave (2026-12-27, openCFS 26.12, 6988 elements, 11768 nodes)

| | by hand | GridForge with openCFS |
|---|---|---|
| energy | 4.06696 mJ | 4.06687 (-0.002 %) |
| inductance | 0.813391 uH | 0.813374 (-0.002 %) |
| resistance | 2.13667 uohm | 2.13693 (+0.01 %) |
| strongest in the iron | 2 T | 2.005 T (+0.2 %) |
| strongest in the copper | 4 mT | 4.012 mT (+0.3 %) |

At the nodes inside the iron the field was typically 0.3 % off and 1.4 % at worst.
On the wire's surface it was typically 6 % off at this mesh, 4 % at 2 mm and 2 % at
1.5 mm: there it bends sharply, and one value is kept for both sides.
