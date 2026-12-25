# A shaft turned, and pulled off its axis, solved by CalculiX

A round steel shaft, 20 mm across and 100 mm long, held at x = 0 and loaded on its other end:

1. **Turned**: a moment of 100 N m about its axis (`100000` N mm).
2. **Pulley**: in its place 500 N downward through a point 30 mm beyond the end and 80 mm to
   the side, as a belt on a pulley would; the end takes the force and the moment it makes.

       GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| | by hand | solved |
|---|---|---|
| turned: how far the end's edge moves | 0.0788 mm | 0.0788 mm |
| turned: shear stress at the surface | 63.7 MPa | within 1.3 MPa everywhere from 20 mm off the root, the loaded end included |
| pulley: how far the end's edge moves | 0.1781 mm | 0.1783 mm |

By hand: 2 T / (pi r^3) and T L / (G J) for the turning, F L^3 / (3 E I) + M L^2 / (2 E I) for the
bending. How the moment is spread: study spec 4.6. The part is `shaft.step`, made from
`shaft.geo` by Gmsh.
