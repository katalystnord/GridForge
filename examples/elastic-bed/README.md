# A beam on an elastic bed, solved by CalculiX

A square steel beam, 10 x 10 x 400 mm, lying on a bed that gives 11.2 MPa for each mm, pressed
at its middle by 1000 N. Half of it is solved: the middle is a plane of symmetry.

    GF_CCX=../../build-ccx/install/bin/ccx ../../build-ninja/src/gf-study run .

| | by hand (a beam with shear, on springs) | solved |
|---|---|---|
| the middle goes down | 0.0907 mm | 0.0902 to 0.0911 mm |
| the ends lift | 0.00426 mm | 0.00426 mm |

The bed also pulls the ends down, as the run's notes say: a beam that only lies on it would lift
off there (`"pushes only": true` beside the stiffness).

More in [docs/elastic-supports.md](../../docs/elastic-supports.md). The part is `beam.step`,
made from `beam.geo` by Gmsh.
