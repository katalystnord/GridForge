# column-stress-table: stiffness and expansion by temperature

`column.step`, its ends held apart, free sideways, brought from 273.15 K to 593.15
K throughout. Young's modulus 210000 MPa at 293.15 K falling to 150000 at 693.15;
expansion 1.2e-5 1/K rising to 1.6e-5 between the same two, the mean from 293.15 K.
One steady thermal stress step (study specs 4.3 and 4.11).

## By hand

At 593.15 K: 165000 MPa and 1.5e-5. From 20 degrees C up it would grow by 1.5e-5 x
300, and it had shrunk by 1.2e-5 x 20 before that: 165000 x 0.00474 = 782.1 MPa of
pressure along it. ccx 2.23's is within 0.008.

Written whole by GridForge (`gf-study deck hot.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-24.
