# A disk with a hole, spinning, solved by CalculiX

A steel disk, 200 mm across and 4 mm thick, with a hole of 40 mm, turning about its own axis
at 5000 and then 10000 turns a minute. A quarter is modeled, cut at two planes of symmetry.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| at 10000 rpm | by hand | solved |
|---|---|---|
| stress round the hole's edge | 71.6 MPa | every stress in the disk within 0.4 MPa of the answer by hand |
| how far the rim grows | 0.00853 mm | 0.00852 to 0.00853 mm |

By hand: the thin rotating disk of Timoshenko and Goodier's *Theory of Elasticity*. At half
the speed everything is a quarter. The part is `disk.step`, made from `disk.geo` by Gmsh.
