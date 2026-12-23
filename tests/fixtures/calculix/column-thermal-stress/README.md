# column-thermal-stress: a hot column between two walls

`column.step`, 10 x 10 mm square, 200 mm tall, steel (E 210000 MPa, nu
0.3, expansion 1.2e-5 /K, conductivity 50 W/(m K)), both ends held at
393.15 K, 100 K above the 293.15 K it starts at, so hot throughout; its
ends kept apart (symmetry on Face5 and Face6), its sides free to widen
(symmetry on Face1 and Face3); one thermal stress step (study spec 4.11).
The mesh of `../column-frequency`.

## By hand

| | by hand | ccx 2.23 |
|---|---|---|
| stress along it, -E alpha dT | -252 MPa | -252 |
| every other stress | 0 | below 1e-9 |
| its sides out, (1 + nu) alpha dT 10 mm | 0.0156 mm | 0.0156 |
| the push on each wall | 25200 N | 25200 |

Written whole by GridForge (`gf-study deck hot.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-23. Temperatures in kelvin.
