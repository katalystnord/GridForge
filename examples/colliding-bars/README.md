# One bar flown into another, solved by CalculiX

Two steel bars, 10 x 10 x 100 mm, end to end 0.01 mm apart. The first flies into the second
at 1 m/s; they are followed for 0.1 ms.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| | by hand | solved |
|---|---|---|
| the force between them, in the mean | 2030 N | 1975 N |
| the first bar after | 0 | 10 mm/s |
| the second bar after | 1000 mm/s | 990 mm/s |

`results/over-time.csv` has the force, both speeds and the energy at each time kept. How it
is worked out: [docs/impact.md](../../docs/impact.md). The part is `bars.step`, made from
`bars.geo` by Gmsh.
