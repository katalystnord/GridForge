# column-ramped: a column whose base is warmed evenly

`../column-warming`'s column and step, its base (Face5) by a table: from 293.15 K
to 393.15 K in 2000 s (study spec 4.11).

## By hand

With r = 0.05 K/s, b = (2n + 1) pi / 2 / L and a = 13.85 mm2/s, the rise at x from
the base after t is r t - sum of 4 r / ((2n + 1) pi b^2 a) sin(b x) (1 - exp(-b^2 a t)).
ccx 2.23's is within 0.22 K of it at every node and time kept.

Written whole by GridForge (`gf-study deck ramped.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
