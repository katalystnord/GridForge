# A shot through a plate, solved by CalculiX

A hard steel shot, 1.5 mm across and 3 mm long, flies at 900 m/s into a plate of 4 x 4 x 2 mm
whose steel tears early (Johnson and Cook's law, D1 0.1, D2 0.4, D3 -1.5: made up for the
example, no measured steel). It is followed for 4 millionths of a second, some six minutes of
solving.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

It needs the CalculiX that GridForge ships, with its repairs. The shot goes on at 475 m/s, and
122 of the plate's 347 elements are gone. What tears depends on the mesh: solve it on a finer one before trusting
the size of a hole or the speed left. `results/over-time.csv` has the force, both speeds, the
share torn and the energy at each time kept. How it works: [docs/impact.md](../../docs/impact.md).
The part is `parts.step`, made from `parts.geo` by Gmsh.
