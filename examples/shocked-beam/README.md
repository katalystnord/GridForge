# A beam whose base is given a shock, solved by CalculiX

A steel beam 200 mm long, 10 mm thick and 16 mm wide, fixed at one end. What it is fixed to
is given half a sine of 15 g over 11 ms; the beam is followed for 30 ms, damping 0.02 of
critical.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| | by hand | solved |
|---|---|---|
| the end's largest movement | 0.1495 mm | 0.1486 mm |
| the largest stress at the root | 15.20 MPa | 15.40 MPa |

The same 15 g held still would move the end 0.132 mm. `results/over-time.csv` has the
movement and the stress at each time kept. How it is worked out:
[docs/response-over-time.md](../../docs/response-over-time.md). The part is `beam.step`,
made from `beam.geo` by Gmsh.
