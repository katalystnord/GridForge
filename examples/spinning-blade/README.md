# How a spinning blade rings, solved by CalculiX

A square steel blade, 10 x 10 x 200 mm, held at its root 50 mm from the axis it turns about at
6000 turns a minute. First the pull outward, then its natural frequencies with that pull in it
(`"preload": true`).

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| first frequency | by hand | solved |
|---|---|---|
| standing still (`preload` off) | 208.9 Hz | 209.0 Hz |
| spinning, in the plane it turns in | 222.4 Hz | 222.6 Hz |
| spinning, across it | 243.8 Hz | 244.0 Hz |

More in [docs/natural-frequencies.md](../../docs/natural-frequencies.md). The part is
`blade.step`, made from `blade.geo` by Gmsh.
