# box-replace: steps that replace what came before

box-setup's box and steel (E 210000 MPa, nu 0.3), its three symmetry
planes held from the start, in three steps on Pulled (600 mm2):

| step | load | replaces | sxx by hand | if a load were kept |
|---|---|---|---|---|
| Pull | force 126000 N in x | no | 210 MPa | |
| Press | pressure -105 MPa | yes | 105 MPa | 315 (the force) |
| Ease | force 31500 N in x | yes | 52.5 MPa | 157.5 (the pressure) |

Each step uniaxial: ux = s / E x, uy = -nu s / E y, uz likewise. The
reaction on Back after Ease is -31500 N.

Written whole by GridForge (`gf-study deck steps.json ../../step/box.step
--size 5 --order 2`), solved by ccx 2.23 (GridForge's own build) on
2026-11-27 with no warning, one increment per step.

## Why the deck looks as it does

ccx 2.23's source: `*BOUNDARY, OP=NEW` drops every boundary a
`*BOUNDARY` card made, the supports from the start too (boundarys.f);
`*CLOAD, OP=NEW` zeroes every force (cloads.f); `*DLOAD, OP=NEW` every
pressure and body load (dloads.f); each only on the step's first card of
its kind. So each replacing step writes all three with OP=NEW, empty if
it has nothing of that kind, and the start's supports again. ccx takes
the empty cards without a warning.

Checked the other way (test_mesh_to_ccx, tests/CMakeLists.txt): solved
with OP=NEW taken off step 2's `*CLOAD`, step 2 gave 315 MPa; off step
3's `*DLOAD`, step 3 gave 157.5 MPa.
