# column-cooling: a column that cools from its steady state

`../column-warming`'s column and step, from its steady state with 0.05 mW/mm3 made
evenly in it and its base (Face5) held at 293.15 K; the heat stops in the first
second (study spec 4.11).

## By hand

Steady, 20 K hotter at its top. Then, with b = (2n + 1) pi / 2 / L and a = 13.85
mm2/s, the rise at x after t is the sum of 2 q / (k L b^3) sin(b x) exp(-b^2 a t).
ccx 2.23's is within 0.062 K of it at every node and time kept. Its own time has
the steady state's 2000 s before it, which gf-calculix takes off.

Written whole by GridForge (`gf-study deck cooling.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
