# column-settled: from a steady state, and nothing changes

`../column-warming-stress`'s column with its top free: its base (Face5) at 393.15
K, a film of 1 mW/(mm2 K) to 293.15 K and 5000 N down on its top (Face6); one
thermal stress step over 2000 s from the steady state of its first moment (study
spec 4.11). The temperature and the film's coefficient are tables of one value.

## By hand

The steady state is `../column-heat`'s, 393.15 K to 313.15 along a straight line. Its
top goes up by 1.2e-5 x 60 x 200 = 0.144 mm for its average rise of 60 K and down
by 5000 x 200 / (210000 x 100) = 0.04762 under the force: 0.09638 mm; and nothing
moves after.

ccx 2.23 stopped at the second step until an energy was asked for in the first
("energy output requests, if any, must be specified in the first step"): it takes
a thermal stress step over time as dynamic, whose energies it keeps.

Written whole by GridForge (`gf-study deck settled.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
