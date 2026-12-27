# A bent busbar: its resistance by hand

A quarter ring of copper, 10 to 30 mm from its axis and 5 mm thick, the bend
of a busbar (`bar.geo`, through Gmsh into `bar.step`). 100 A enter by one end;
the other is held at 0 V; every other face is insulated. One electric current
step (study spec 4.17), meshed at 2 mm, quadratic, solved by openCFS. The
copper's conductivity, 59.59 MS/m, is that of FreeCAD's Copper-Generic card.

Open the folder in GridForge, mesh and Run; or without a window:

    tools/build-opencfs.sh      # once, from the repository's top
    GF_CFS=build-opencfs/install/bin/cfs build-ninja/src/gf-study run examples/copper-busbar

## The hand answers

The current runs in circles about the axis. With a and b the radii, t the
thickness and s the conductivity:

- the resistance is (pi/2) / (s t ln(b/a)) = 4.79879 micro-ohm;
- the heat it makes is I^2 R = 47.9879 mW;
- the current crowds to the inside of the bend: I / (t a ln(b/a)) =
  1.82048 A/mm2 there, where it would be 1 spread evenly.

## What it gave (2026-12-27, openCFS 26.12, 3215 elements, 5698 nodes)

| | by hand | GridForge with openCFS |
|---|---|---|
| resistance | 4.79879 micro-ohm | 4.79877 (-0.0005 %) |
| heat made | 47.9879 mW | 47.9882 (+0.0006 %) |
| largest current density, in one element | 1.82048 A/mm2 | 1.82682 (+0.35 %) |
