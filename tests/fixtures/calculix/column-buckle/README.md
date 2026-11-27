# column-buckle: a column buckling under a load on its top

`column.step`: a column 10 x 10 mm square, 200 mm tall, steel (E 210000
MPa, nu 0.3), fixed at its base (Base, z = 0: every node held in x, y,
z), 1 N down on its top (Top, z = 200), one buckling step of 3 modes
(study spec 4.5). Meshed at 5 mm, quadratic, without the thin-wall rule
(`--through-wall 0`: the column would count as a wall 10 mm thick and be
meshed at 3.3 mm throughout): 844 elements, 1859 nodes.

## By hand

A cantilever buckles at Euler's load

    P = pi^2 E I / (4 L^2),  I = 10^4 / 12 = 833.33 mm4,  L = 200 mm
      = 10794.88 N

the same about either axis of the square section, so the first two
modes are one load. The next is the second mode, 9 P = 97153.9 N by
Euler; for it the column is no longer slender enough to leave out its
shear: with Timoshenko's P / (1 + P / (k G A)), Cowper's k = 10 (1 + nu)
/ (12 + 11 nu) = 0.8497, it is 95797.7 N (for the first mode the shear
takes 0.16 %).

| mode | by hand | ccx 2.23 (5 mm) | |
|---|---|---|---|
| 1 | 10794.88 (Euler) | 10813.53694 | +0.17 % |
| 2 | the same | 10813.65461 | 1.1e-5 from mode 1 |
| 3 | 95797.7 (with shear; 97153.9 by Euler) | 95786.14480 | -0.012 % (-1.41 % from Euler) |

The shapes: w(z) = 1 - cos(pi z / 2L) for the first, 1 - cos(3 pi z /
2L) for the second bending mode, sideways; at half height 0.2929 and
1.7071 of the top's. ccx, at the column's corner edge: 0.2919 and
1.7038. None at the base.

Finer meshes come down towards Euler, measured the same way: 10801.31 at
2.5 mm, 10800.49 at 2 mm (+0.05 %); a 3D column fixed over its whole
base face is a little stiffer than the beam theory's.

Written whole by GridForge (`gf-study deck buckle.json
../../step/column.step --size 5 --order 2 --through-wall 0`), solved by
ccx 2.23 (GridForge's own build) on 2026-11-27 without a warning. The
.frd holds the static solution under the load (its value 0), then each
mode with its buckling factor as the value (ICTYPE 4, frdheader.c); the
.dat lists the factors to 7 digits, the .frd to 10. ccx's default
accuracy (0.01) gave the same factors as 1e-8 to every digit written.

## What ccx does around a buckling step (checked, 2026-11-27)

On this column, by decks written for it: a static step of 1000 N on top
before the buckling step left the factor of its own 1 N at 10813.64 (the
earlier load neither scaled nor a preload); the top held sideways in
that static step raised it to 86477 (supports carry into the buckling
step: fixed at the base and pinned at the top); a static step after it
held the buckling step's 1 N and not the 1000 N. Hence the study's
rules: a buckling step is the last, and takes its own loads only.

Checked the other way (tests/CMakeLists.txt): solved with E 200000, the
factors were 10298.6 and 91225.1: red.
