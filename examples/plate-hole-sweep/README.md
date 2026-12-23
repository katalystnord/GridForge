# A plate with a hole, for five radii and two loads

The plate of [plate-hole-refine](../plate-hole-refine/README.md), its hole
drawn from 1.5 to 3.5 mm in radius (`plate.geo`, by Gmsh) and pulled by
1250 and 2500 N on the quarter model: ten cases
([docs/parameter-studies.md](../../docs/parameter-studies.md)). The mesh is
3 mm, and 0.3 mm at the hole.

    GF_CCX=../../build-ccx/install/bin/ccx \
        ../../build-ninja/src/gf-study sweep sweep.json -o /tmp/plates --jobs 4

## What it gave (2026-12-23, ccx 2.23)

| radius | force, quarter model | peak von Mises | Heywood | apart |
|---|---|---|---|---|
| 1.5 mm | 1250 N | 151.3 MPa | 153.8 MPa | -1.6 % |
| 1.5 mm | 2500 N | 302.6 MPa | 307.5 MPa | -1.6 % |
| 2 mm | 1250 N | 156.2 MPa | 157.0 MPa | -0.5 % |
| 2 mm | 2500 N | 312.4 MPa | 314.0 MPa | -0.5 % |
| 2.5 mm | 1250 N | 162.7 MPa | 161.5 MPa | +0.8 % |
| 2.5 mm | 2500 N | 325.4 MPa | 322.9 MPa | +0.8 % |
| 3 mm | 1250 N | 168.7 MPa | 167.4 MPa | +0.8 % |
| 3 mm | 2500 N | 337.4 MPa | 334.7 MPa | +0.8 % |
| 3.5 mm | 1250 N | 177.0 MPa | 175.0 MPa | +1.2 % |
| 3.5 mm | 2500 N | 354.1 MPa | 349.9 MPa | +1.2 % |

Heywood is the formula of plate-hole-refine's README, 2 + (1 - d/W)^3 on
the net section. It is an empirical fit for the largest principal stress
in a flat plate, so it is a check on the trend, not on the last percent.
Twice the force gives twice the stress and the displacement, as a linear
solve must.

The fine mesh at the hole is needed: at 3 mm throughout, the 1.5 mm hole's
peak came out 279 MPa, 9 % under the formula. At 0.5 mm the three radii
tried (1.5, 2.5 and 3.5 mm) were within 0.7 % of what 0.3 mm gives.
