# column-warming-stress: the warming column between two walls

`../column-warming`'s column and heating, its ends kept apart (symmetry on Face5
and Face6) and its sides free (symmetry on Face1 and Face3), E 210000 MPa, nu
0.3, expansion 1.2e-5 /K; one thermal stress step over 2000 s, in steps of at
most 20 s, kept every 500 s.

## By hand

The push on each wall is E A alpha times the average rise, whatever the
temperatures are along the column: Betti's theorem, against an even pull along
it, which leaves its sides free of stress. ccx 2.23's is that within 1e-6 at each time kept, the
average taken from its own temperatures; those are within 0.42 K of the series
of `../column-warming`.

Written whole by GridForge (`gf-study deck warming.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24. Temperatures in kelvin.
