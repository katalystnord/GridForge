# column-heat: heat along a column

`column.step`, 10 x 10 mm square, 200 mm tall, conductivity 50 W/(m K);
its base (Face5) held at 393.15 K (120 degrees C), a film of 1 mW/(mm2 K),
which is 1000 W/(m2 K), to 293.15 K (20 degrees C) on its top (Face6), its
sides insulated; one heat step (study spec 4.11). The mesh of
`../column-frequency`.

## By hand

The bar and the film in series: q = 100 / (200 / 50 + 1 / 1) = 20 mW/mm2.

| | by hand | ccx 2.23 |
|---|---|---|
| the top | 313.15 K | 313.15 |
| along it | a straight line | the same |
| the heat flux | 20 mW/mm2 | 20 |
| the heat in at the base | 2000 mW | 2000 |

Written whole by GridForge (`gf-study deck heat.json ../../step/column.step
--size 5 --order 2 --through-wall 0`), solved by ccx 2.23 (GridForge's own
build) on 2026-12-23. Temperatures in kelvin.
