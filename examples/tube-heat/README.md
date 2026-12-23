# A thick tube, hot inside: its temperature, heat and stress by hand

A steel tube, 20 mm inside radius and 40 mm outside, held at 120 °C
inside and 20 °C outside, its length held: a quarter of it, 10 mm long
(`tube.geo`, through Gmsh into `tube.step`). E = 210 GPa, Poisson's ratio
0.3, conductivity 50 W/(m K), expansion 1.2e-5 per K. Symmetry on the four
cut faces; free of stress at 20 °C. One thermal stress step (study spec
4.11), meshed at 2 mm, quadratic.

Open the folder in GridForge, mesh and Run; or without a window:

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .
    python3 check.py steps/solve/runs/1/work/job.frd

`check.py` reads ccx's own `.frd`, not GridForge's converted results, and
works the hand answers out itself.

## The hand answers

With a and b the radii, dT the 100 K between them, L the length:

- the temperature falls as the logarithm of the radius;
- the heat through the quarter is (1/4) 2 pi k L dT / ln(b/a) = 113309 mW;
- the hoop stress of a long tube is
  E alpha dT / (2 (1 - nu) ln(b/a)) (1 - ln(b/r) - a^2/(b^2 - a^2) (1 + b^2/r^2) ln(b/a)):
  the hot inside is pressed, the cold outside pulled. This is the usual
  thick-cylinder formula, written from memory and not looked up in a book
  here; ccx, which does not know it, agrees with it.

## What it gave (2026-12-23, ccx 2.23, 5178 C3D10, 8729 nodes, 5 s)

| | by hand | ccx |
|---|---|---|
| temperature, anywhere | | at most 0.007 K off |
| heat in at the inside | 113309.0 mW | 113309.1 |
| heat out at the outside | 113309.0 mW | 113309.1 |
| hoop stress, inside | -220.31 MPa | -220.13 (nodes -221.34 to -218.53) |
| hoop stress, outside | 139.69 MPa | 139.75 (nodes 139.59 to 140.06) |

Between the walls a node's hoop stress is at most 2.2 MPa off.
