# box-contact: two blocks pushed together through a contact

`twoboxes.step`: two 10 x 10 x 10 mm blocks side by side, x 0 to 10 and
10 to 20, meshed **apart** (study spec 4.9): each its own faces, a face
each at x = 10 (Face2 on the first, Face7 on the second), no node shared.
Steel, E 210000 MPa, nu 0.3. Symmetry on x = 0 (End), y = 0 and z = 0 of
both blocks (Side, Bottom). Face-to-face penalty contact between Face2
(dependent) and Face7 (independent), frictionless, stiffness K = 210000
MPa/mm. The far end (Pressed, x = 20) is moved -0.021 mm in x.

## By hand

Each block is in uniaxial compression, the contact a spring of K per
unit area between them, all in series:

    s = -d / (L1 / E + L2 / E + 1 / K)
      = -0.021 / (10/210000 + 10/210000 + 1/210000) = -210 MPa

| what | by hand | ccx 2.23 |
|---|---|---|
| sxx, every node | -210 MPa | -209.998 (extrapolated to the nodes) |
| overclosure s / K | 0.001 mm | |
| ux at x = 10, first block | s / E x = -0.010 mm | -0.010 |
| ux at x = 10, second block | -0.010 - 0.001 = -0.011 mm | -0.011 |
| ux at x = 20 | -0.021 mm (given) | -0.021 |
| reaction on Pressed (100 mm2) | -21000 N | -21000.0 |
| uy, uz | -nu s / E y, likewise z, in both | |
| CPRESS on Face2's 21 nodes, 0 elsewhere | 210 MPa | 210 |
| COPEN there (negative: gone into) | -0.001 mm | -0.001 |

Face to face, ccx's linear pressure-overclosure is truly bilinear (no
pressure while apart, c0 = 0: the manual's "Face-to-Face Penalty
Contact"), so the spring is exact and the answer holds at every node.

The contact results are at the dependent side's nodes only, as the
manual's *CONTACT FILE says.

Written whole by GridForge (`gf-study deck push.json
../../step/twoboxes.step --size 5 --order 2`; the set-up has contact, so
the solids are meshed apart), solved by ccx 2.23 (GridForge's own build)
on 2026-11-27 in one increment of two iterations. ccx says two things,
both expected: the tension value at large clearances it fills in is for
node-to-surface contact only, and a step with contact is nonlinear, so
it takes its default increments (1, 1).

Checked the other way (tests/CMakeLists.txt): solved with K = 105000,
sxx came out -200.45 MPa and the reaction -20045 N (by hand: -0.021 /
(22/210000) = -200.45): red.
