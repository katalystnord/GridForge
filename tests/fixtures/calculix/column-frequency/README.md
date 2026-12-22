# column-frequency: a column ringing by itself

`column.step`, the column of `../column-buckle`: 10 x 10 mm square, 200 mm
tall, steel (E 210000 MPa, nu 0.3, density 7.85e-9 t/mm3), fixed at its
base (Base, z = 0: every node held in x, y, z), no load; one frequency
step of 6 modes (study spec 4.5). The same mesh: 5 mm, quadratic, without
the thin-wall rule, 844 elements, 1859 nodes.

## By hand

A cantilever's bending modes ring at

    f = b^2 / (2 pi) sqrt(E I / (rho A L^4)),  I = 10^4 / 12 mm4, A = 100 mm2

with b = 1.875104, 4.694091 and 7.854757 for the first three, each the
same about both axes of the square section, so the modes come in pairs.
The formula leaves out the column's shear and the turning of its
sections, which slow the higher modes the more.

| modes | by hand (Hz) | ccx 2.23 (Hz) | |
|---|---|---|---|
| 1, 2 | 208.879 | 209.2576, 209.2588 | +0.18 % |
| 3, 4 | 1309.02 | 1296.702, 1296.865 | -0.94 % |
| 5, 6 | 3665.30 | 3568.035, 3569.305 | -2.7 % |

The column's first twisting mode is near 3683 Hz by hand and its first
stretching mode at 6465 Hz, both above the six asked for.

Written whole by GridForge (`gf-study deck ring.json
../../step/column.step --size 5 --order 2 --through-wall 0`), solved by
ccx 2.23 (GridForge's own build) on 2026-12-22. The .frd holds each mode
with its frequency, in cycles per second, as its value (ICTYPE 2, MODAL
in its header); the .dat lists the same to 7 digits.

## What ccx does around a frequency step (checked, 2026-12-22)

On this column, by decks written for it:

- A static step pressing its top before the frequency step, a force
  inside the step, or its base moved 0.01 mm: each frequency as it was, to
  every digit. With `*STEP, PERTURBATION` the same static step took mode 1
  from 209.26 to 197.64 Hz: only so do loads count. Hence a frequency
  step takes no load.
- A support inside the step counts: the top held too gave 1317.1 Hz
  (1329.2 by hand, held at both ends).
- No support at all: six modes near 0 (at most 0.0028 Hz), the column's
  free movements, then 1317.6 Hz.
- No density: ccx stops ("no density was assigned"), so GridForge refuses
  the deck, naming the material.
