# A beam shaken at its end, solved by CalculiX

A steel beam 200 mm long, 10 mm thick and 16 mm wide, fixed at one end. 10 N across the
other end come and go, at every frequency from 20 to 1500 Hz; damping 0.02 of critical.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| | by hand | solved |
|---|---|---|
| first bending | 208.9 Hz | 209.3 Hz |
| the end's swing there | 2.311 mm | 2.302 mm |
| the stress at the root there | 213.3 MPa | 216.8 MPa |

The same 10 N standing still move the end 0.095 mm. `results/over-frequency.csv` has
the swing and the stress at each frequency. How it is worked out:
[docs/frequency-response.md](../../docs/frequency-response.md). The part is `beam.step`,
made from `beam.geo` by Gmsh.
