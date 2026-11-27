# column-preload: a column buckling on a preload

column-buckle's column (`column.step`, steel, fixed at its base, meshed
the same: 5 mm, quadratic, no thin-wall rule; the same mesh.inp but its
first line), in two steps: Press, a static step of 5000 N down on its
top; then Buckle, a buckling step of 1 N and 3 modes with `"preload":
true` (study spec 4.5), written `*STEP, PERTURBATION`.

## By hand

Linear buckling: the column buckles when the stress the preload and the
buckling load make together reaches what column-buckle found for the
buckling load alone, and both make stress of the same pattern (the same
load on the same face). So with P0 = 5000 N first, the factor for 1 N is

    lambda = lambda0 - 5000

on the same mesh, where lambda0 are column-buckle's factors (so the
mesh's own error cancels).

| mode | column-buckle | by hand | ccx 2.23 | |
|---|---|---|---|---|
| 1 | 10813.53694 | 5813.537 | 5812.242951 | 1.2e-4 of lambda0 below |
| 2 | 10813.65461 | 5813.655 | 5812.355417 | 1.2e-4 below |
| 3 | 95786.14480 | 90786.14 | 90756.19074 | 3.1e-4 below |

Not explained yet: ccx's factors are a little below the hand answer.
The preload shortens the column by a strain of 2.4e-4 (5000 / (E A)),
which is of that order; ccx may take the preloaded state's geometry or
stiffness further than linear buckling does. Held to 5e-4 of lambda0 in
test_mesh_to_ccx, and said here rather than hidden.

Written whole by GridForge (`gf-study deck preload.json
../../step/column.step --size 5 --order 2 --through-wall 0`), solved by
ccx 2.23 (GridForge's own build) on 2026-11-27 without a warning. The
.frd holds the static step's increment (value 1), then the buckling
step's static solution under its own load (value 0) and each mode.

Checked the other way (tests/CMakeLists.txt): solved without
PERTURBATION, the first factor was 10813.54, column-buckle's: red.
